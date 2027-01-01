#include "core/animation_mixer.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "core/physics.h"
#include "core/slot_values.h"

namespace
{
// A mixed attachment or IK bend direction switches once it carries at least half the weight,
// as with Spine's default attachment threshold.
constexpr double switchThreshold = 0.5;

// The mixed movement before the sway: the pose and the physics settings.
struct MixedPose
{
   Pose pose;
   std::vector<PhysicsValue> physics;  // by physics constraint
};

// Which frames the mix samples: those a game shows (whole frames), or the movement in between,
// which the sway follows.
enum class FrameTiming
{
   Shown,
   Continuous
};

// What one track sets, and how strongly (0 where none of its animations keys a value).
struct TrackPose
{
   Pose pose;
   std::vector<PhysicsValue> physics;               // by physics constraint
   std::vector<double> rotateWeights;               // by bone
   std::vector<double> translateWeights;            // by bone
   std::vector<double> scaleWeights;                // by bone
   std::vector<double> shearWeights;                // by bone
   std::vector<double> attachmentWeights;           // by slot
   std::vector<double> ikWeights;                   // by IK constraint
   std::vector<double> pathWeights;                 // by path constraint
   std::vector<double> transformWeights;            // by transform constraint
   std::vector<double> sliderWeights;               // by slider
   std::vector<double> colorWeights;                // by slot
   std::map<DeformTarget, double> sequenceWeights;  // sequence pictures the track shows an image of
   double drawOrderWeight = 0;
   double physicsWeight = 0;
};

bool isPlayable(const std::vector<Animation>& animations, const MixStep& step)
{
   return (step.animation >= 0) && (step.animation < static_cast<int>(animations.size()));
}

double keyedWeight(bool isKeyed)
{
   return isKeyed ? 1.0 : 0.0;
}

double weightOf(const std::map<DeformTarget, double>& weights, const DeformTarget& target)
{
   const auto it = weights.find(target);
   return (it != weights.end()) ? it->second : 0.0;
}

double interpolateDegrees(double a, double b, double t)
{
   return a + wrapDegrees(b - a) * t;
}

// The frame a game shows `seconds` into the animation: loops repeat, once-only holds the end.
int frameAt(const Animation& animation, double seconds)
{
   const std::vector<int> frames = animation.playbackFrames();
   if (frames.empty())
   {
      return 0;
   }
   const int count = static_cast<int>(frames.size());
   const int index = static_cast<int>(std::floor(seconds * millisecondsPerSecond / animation.frameMilliseconds));
   if (animation.loopMode == LoopMode::Once)
   {
      return frames[std::clamp(index, 0, count - 1)];
   }
   return frames[wrapFrame(index, count)];
}

// Moves every physics setting of `values` towards `towards` by `t` (0..1).
void blendPhysics(std::vector<PhysicsValue>& values, const std::vector<PhysicsValue>& towards, double t)
{
   for (size_t i = 0; (i < values.size()) && (i < towards.size()); ++i)
   {
      for (const PhysicsProperty& property : physicsProperties)
      {
         values[i].*(property.value) = interpolate(values[i].*(property.value), towards[i].*(property.value), t);
      }
   }
}

// The frame of `animation` `seconds` into it: a whole frame as shown, or in between.
double frameIn(const Animation& animation, double seconds, FrameTiming timing)
{
   if (timing == FrameTiming::Shown)
   {
      return frameAt(animation, seconds);
   }
   return frameAtPosition(animation, std::max(0.0, seconds) * millisecondsPerSecond / animation.frameMilliseconds);
}

TrackPose sampleAnimation(const Rig& rig, const Animation& animation, double seconds, FrameTiming timing)
{
   const double frame = frameIn(animation, seconds, timing);
   TrackPose sampled{.pose = samplePose(rig, animation, frame), .physics = samplePhysics(rig, animation, frame)};
   sampled.rotateWeights.assign(rig.bones.size(), 0.0);
   sampled.translateWeights.assign(rig.bones.size(), 0.0);
   sampled.scaleWeights.assign(rig.bones.size(), 0.0);
   sampled.shearWeights.assign(rig.bones.size(), 0.0);
   sampled.attachmentWeights.assign(rig.slots.size(), 0.0);
   sampled.ikWeights.assign(rig.ikConstraints.size(), 0.0);
   sampled.pathWeights.assign(rig.pathConstraints.size(), 0.0);
   sampled.transformWeights.assign(rig.transformConstraints.size(), 0.0);
   sampled.sliderWeights.assign(rig.sliders.size(), 0.0);
   sampled.colorWeights.assign(rig.slots.size(), 0.0);
   sampled.drawOrderWeight = keyedWeight(!animation.drawOrder.empty());
   for (const auto& [bone, timelines] : animation.bones)
   {
      if (bone < static_cast<int>(rig.bones.size()))
      {
         sampled.rotateWeights[bone] = keyedWeight(!timelines.rotate.empty());
         sampled.translateWeights[bone] = keyedWeight(!timelines.translate.empty());
         sampled.scaleWeights[bone] = keyedWeight(!timelines.scale.empty());
         sampled.shearWeights[bone] = keyedWeight(!timelines.shear.empty());
      }
   }
   sampled.physicsWeight = keyedWeight(!animation.physics.empty());
   for (const auto& [slot, keys] : animation.attachments)
   {
      if (slot < static_cast<int>(rig.slots.size()))
      {
         sampled.attachmentWeights[slot] = keyedWeight(!keys.empty());
      }
   }
   // Light and dark (tint black) colours mix together, as Spine's two-colour keys.
   for (const auto* timelines : {&animation.colors, &animation.darkColors})
   {
      for (const auto& [slot, keys] : *timelines)
      {
         if ((slot < static_cast<int>(rig.slots.size())) && !keys.empty())
         {
            sampled.colorWeights[slot] = 1.0;
         }
      }
   }
   for (const auto& [constraint, keys] : animation.ik)
   {
      if (constraint < static_cast<int>(rig.ikConstraints.size()))
      {
         sampled.ikWeights[constraint] = keyedWeight(!keys.empty());
      }
   }
   for (const auto& [constraint, timelines] : animation.paths)
   {
      if (constraint < static_cast<int>(rig.pathConstraints.size()))
      {
         sampled.pathWeights[constraint] = keyedWeight(!timelines.isEmpty());
      }
   }
   for (const auto& [slider, timelines] : animation.sliders)
   {
      if (slider < static_cast<int>(rig.sliders.size()))
      {
         sampled.sliderWeights[slider] = keyedWeight(!timelines.isEmpty());
      }
   }
   for (const auto& [constraint, keys] : animation.transforms)
   {
      if (constraint < static_cast<int>(rig.transformConstraints.size()))
      {
         sampled.transformWeights[constraint] = keyedWeight(!keys.empty());
      }
   }
   // Only sequence pictures past their first key have an image in the sampled pose.
   for (const auto& [target, index] : sampled.pose.sequenceIndices)
   {
      sampled.sequenceWeights[target] = 1.0;
   }
   return sampled;
}

// The tint black of `slot` between `a`'s (t = 0) and `b`'s (t = 1).
std::optional<Color> mixedDarkColor(const Pose& a, const Pose& b, size_t slot, double t)
{
   return blendDarkColors({a.darkColors.at(slot)}, {b.darkColors.at(slot)}, t).front();
}

// Crossfades `to` over `from` (progress 0: only `from`, 1: only `to`). A value keyed by both
// moves between the two; a value keyed by one only fades its weight in or out.
TrackPose crossfade(const TrackPose& from, const TrackPose& to, double progress)
{
   TrackPose mixed = to;
   const auto mixWeights = [progress](double fromWeight, double toWeight, double& weight, double& share)
   {
      const double fading = fromWeight * (1.0 - progress);
      const double rising = toWeight * progress;
      weight = fading + rising;
      share = (weight > 0.0) ? (rising / weight) : 1.0;
   };
   double share = 0;
   for (size_t i = 0; i < mixed.pose.bones.size(); ++i)
   {
      BoneLocal& bone = mixed.pose.bones[i];
      const BoneLocal& fromBone = from.pose.bones[i];
      mixWeights(from.rotateWeights[i], to.rotateWeights[i], mixed.rotateWeights[i], share);
      bone.rotation = interpolateDegrees(fromBone.rotation, bone.rotation, share);
      mixWeights(from.translateWeights[i], to.translateWeights[i], mixed.translateWeights[i], share);
      bone.position = interpolate(fromBone.position, bone.position, share);
      mixWeights(from.scaleWeights[i], to.scaleWeights[i], mixed.scaleWeights[i], share);
      bone.scale = interpolate(fromBone.scale, bone.scale, share);
      mixWeights(from.shearWeights[i], to.shearWeights[i], mixed.shearWeights[i], share);
      bone.shear = interpolate(fromBone.shear, bone.shear, share);
   }
   for (size_t i = 0; i < mixed.pose.attachments.size(); ++i)
   {
      mixWeights(from.attachmentWeights[i], to.attachmentWeights[i], mixed.attachmentWeights[i], share);
      if (share < switchThreshold)
      {
         mixed.pose.attachments[i] = from.pose.attachments[i];
      }
   }
   for (size_t i = 0; i < mixed.pose.ik.size(); ++i)
   {
      mixWeights(from.ikWeights[i], to.ikWeights[i], mixed.ikWeights[i], share);
      mixed.pose.ik[i].mix = interpolate(from.pose.ik[i].mix, mixed.pose.ik[i].mix, share);
      if (share < switchThreshold)
      {
         mixed.pose.ik[i].bendPositive = from.pose.ik[i].bendPositive;
      }
   }
   for (size_t i = 0; i < mixed.pose.paths.size(); ++i)
   {
      mixWeights(from.pathWeights[i], to.pathWeights[i], mixed.pathWeights[i], share);
      mixed.pose.paths[i] = interpolate(from.pose.paths[i], mixed.pose.paths[i], share);
   }
   for (size_t i = 0; i < mixed.pose.sliders.size(); ++i)
   {
      mixWeights(from.sliderWeights[i], to.sliderWeights[i], mixed.sliderWeights[i], share);
      mixed.pose.sliders[i] = interpolate(from.pose.sliders[i], mixed.pose.sliders[i], share);
   }
   for (size_t i = 0; i < mixed.pose.transforms.size(); ++i)
   {
      mixWeights(from.transformWeights[i], to.transformWeights[i], mixed.transformWeights[i], share);
      mixed.pose.transforms[i] = interpolate(from.pose.transforms[i], mixed.pose.transforms[i], share);
   }
   // A sequence shows one image at a time: it switches like an attachment.
   for (const auto& [target, fromWeight] : from.sequenceWeights)
   {
      mixed.sequenceWeights.try_emplace(target, 0.0);
   }
   for (auto& [target, weight] : mixed.sequenceWeights)
   {
      mixWeights(weightOf(from.sequenceWeights, target), weightOf(to.sequenceWeights, target), weight, share);
      if (share < switchThreshold)
      {
         mixed.pose.sequenceIndices[target] = from.pose.sequenceIndices.at(target);
      }
   }
   for (size_t i = 0; i < mixed.pose.colors.size(); ++i)
   {
      mixWeights(from.colorWeights[i], to.colorWeights[i], mixed.colorWeights[i], share);
      mixed.pose.colors[i] = interpolate(from.pose.colors[i], mixed.pose.colors[i], share);
      mixed.pose.darkColors[i] = mixedDarkColor(from.pose, mixed.pose, i, share);
   }
   mixWeights(from.drawOrderWeight, to.drawOrderWeight, mixed.drawOrderWeight, share);
   if (share < switchThreshold)
   {
      mixed.pose.drawOrder = from.pose.drawOrder;
   }
   mixed.pose.deforms = blendDeforms(from.pose.deforms, to.pose.deforms, progress);
   mixWeights(from.physicsWeight, to.physicsWeight, mixed.physicsWeight, share);
   mixed.physics = from.physics;
   blendPhysics(mixed.physics, to.physics, share);
   return mixed;
}

// What `track` sets at `seconds`, or nothing when it has no playable step.
std::optional<TrackPose>
sampleTrack(const Rig& rig, const std::vector<Animation>& animations, const MixTrack& track, double seconds, FrameTiming timing)
{
   std::optional<TrackPose> result;
   double stepStart = 0;
   double previousStart = 0;
   const MixStep* previous = nullptr;
   for (const MixStep& step : track.steps)
   {
      if (!isPlayable(animations, step))
      {
         continue;
      }
      if ((previous != nullptr) && (seconds < stepStart))
      {
         break;
      }
      const double intoStep = seconds - stepStart;
      result = sampleAnimation(rig, animations[step.animation], intoStep, timing);
      if ((previous != nullptr) && (intoStep < step.mixSeconds))
      {
         const TrackPose fading = sampleAnimation(rig, animations[previous->animation], seconds - previousStart, timing);
         result = crossfade(fading, *result, intoStep / step.mixSeconds);
      }
      previous = &step;
      previousStart = stepStart;
      stepStart += playthroughSeconds(animations[step.animation]);
   }
   return result;
}

// Lays `upper` over `lower`, each value by its weight times `alpha`.
void layer(MixedPose& mixed, const TrackPose& upper, double alpha)
{
   Pose& lower = mixed.pose;
   blendPhysics(mixed.physics, upper.physics, alpha * upper.physicsWeight);
   for (size_t i = 0; i < lower.bones.size(); ++i)
   {
      BoneLocal& bone = lower.bones[i];
      const BoneLocal& over = upper.pose.bones[i];
      bone.rotation = interpolateDegrees(bone.rotation, over.rotation, alpha * upper.rotateWeights[i]);
      bone.position = interpolate(bone.position, over.position, alpha * upper.translateWeights[i]);
      bone.scale = interpolate(bone.scale, over.scale, alpha * upper.scaleWeights[i]);
      bone.shear = interpolate(bone.shear, over.shear, alpha * upper.shearWeights[i]);
   }
   for (size_t i = 0; i < lower.attachments.size(); ++i)
   {
      if (alpha * upper.attachmentWeights[i] >= switchThreshold)
      {
         lower.attachments[i] = upper.pose.attachments[i];
      }
   }
   for (size_t i = 0; i < lower.ik.size(); ++i)
   {
      const double weight = alpha * upper.ikWeights[i];
      lower.ik[i].mix = interpolate(lower.ik[i].mix, upper.pose.ik[i].mix, weight);
      if (weight >= switchThreshold)
      {
         lower.ik[i].bendPositive = upper.pose.ik[i].bendPositive;
      }
   }
   for (size_t i = 0; i < lower.paths.size(); ++i)
   {
      lower.paths[i] = interpolate(lower.paths[i], upper.pose.paths[i], alpha * upper.pathWeights[i]);
   }
   for (size_t i = 0; i < lower.sliders.size(); ++i)
   {
      lower.sliders[i] = interpolate(lower.sliders[i], upper.pose.sliders[i], alpha * upper.sliderWeights[i]);
   }
   for (size_t i = 0; i < lower.transforms.size(); ++i)
   {
      lower.transforms[i] = interpolate(lower.transforms[i], upper.pose.transforms[i], alpha * upper.transformWeights[i]);
   }
   for (const auto& [target, weight] : upper.sequenceWeights)
   {
      if (alpha * weight >= switchThreshold)
      {
         lower.sequenceIndices[target] = upper.pose.sequenceIndices.at(target);
      }
   }
   for (size_t i = 0; i < lower.colors.size(); ++i)
   {
      lower.colors[i] = interpolate(lower.colors[i], upper.pose.colors[i], alpha * upper.colorWeights[i]);
      lower.darkColors[i] = mixedDarkColor(lower, upper.pose, i, alpha * upper.colorWeights[i]);
   }
   if (alpha * upper.drawOrderWeight >= switchThreshold)
   {
      lower.drawOrder = upper.pose.drawOrder;
   }
   // Only keyed meshes have pushes in a sampled pose, so each one lays over fully.
   for (const auto& [target, offsets] : upper.pose.deforms)
   {
      lower.deforms[target] = interpolate(lower.deforms[target], offsets, alpha);
   }
}

// The movement of all tracks `seconds` after they started, before the sway. Track 0 plays over
// the setup pose.
MixedPose mixMovement(
   const Rig& rig,
   const std::vector<Animation>& animations,
   const std::vector<MixTrack>& tracks,
   double seconds,
   FrameTiming timing
)
{
   MixedPose mixed{setupPose(rig), samplePhysics(rig, Animation{}, 0)};
   for (const MixTrack& track : tracks)
   {
      if (const auto sampled = sampleTrack(rig, animations, track, seconds, timing))
      {
         layer(mixed, *sampled, track.alpha);
      }
   }
   return mixed;
}

// The sway gets the mixed movement this often a second, as from a game running at 60 fps.
constexpr double swayUpdatesPerSecond = 60.0;
// Update times may land a rounding error after the time asked for.
constexpr double updateTolerance = 1e-9;
}  // namespace

MixPlayer::MixPlayer(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks)
    : _rig(rig), _animations(animations), _tracks(tracks), _sway(rig)
{
   const MixedPose start = mixMovement(_rig, _animations, _tracks, 0, FrameTiming::Continuous);
   _sway.update(start.pose, start.physics, 0);
}

Pose MixPlayer::poseAt(double seconds)
{
   if (seconds < _roundSeconds)
   {
      // The mix started over: the sway carries on from its end into the new round.
      advanceTo(std::max(_roundSeconds, mixSeconds(_animations, _tracks)));
      _roundStart += _roundSeconds;
   }
   advanceTo(seconds);
   const MixedPose shown = mixMovement(_rig, _animations, _tracks, seconds, FrameTiming::Shown);
   return _sway.apply(shown.pose, shown.physics);
}

void MixPlayer::advanceTo(double seconds)
{
   const double updateSeconds = 1.0 / swayUpdatesPerSecond;
   while ((_updates + 1) * updateSeconds <= _roundStart + seconds + updateTolerance)
   {
      ++_updates;
      const double intoRound = std::max(0.0, _updates * updateSeconds - _roundStart);
      const MixedPose moved = mixMovement(_rig, _animations, _tracks, intoRound, FrameTiming::Continuous);
      _sway.update(moved.pose, moved.physics, updateSeconds);
   }
   _roundSeconds = seconds;
}

double playthroughSeconds(const Animation& animation)
{
   const double frames = static_cast<double>(animation.playbackFrames().size());
   return frames * animation.frameMilliseconds / millisecondsPerSecond;
}

double trackSeconds(const std::vector<Animation>& animations, const MixTrack& track)
{
   double seconds = 0;
   for (const MixStep& step : track.steps)
   {
      if (isPlayable(animations, step))
      {
         seconds += playthroughSeconds(animations[step.animation]);
      }
   }
   return seconds;
}

Pose mixTracks(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks, double seconds)
{
   return MixPlayer(rig, animations, tracks).poseAt(seconds);
}

double mixSeconds(const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks)
{
   double seconds = 0;
   for (const MixTrack& track : tracks)
   {
      seconds = std::max(seconds, trackSeconds(animations, track));
   }
   return seconds;
}

std::string mixLabel(const MixSetup& mix, const std::vector<Animation>& animations)
{
   if (!mix.name.empty())
   {
      return mix.name;
   }
   std::string label;
   for (const MixTrack& track : mix.tracks)
   {
      std::string steps;
      for (const MixStep& step : track.steps)
      {
         if (isPlayable(animations, step))
         {
            steps += (steps.empty() ? "" : " > ") + animations[step.animation].name;
         }
      }
      if (!steps.empty())
      {
         label += (label.empty() ? "" : " + ") + steps;
      }
   }
   return label.empty() ? std::string("empty mix") : label;
}

void forgetAnimation(std::vector<MixSetup>& mixes, int deletedAnimation)
{
   for (MixSetup& mix : mixes)
   {
      for (MixTrack& track : mix.tracks)
      {
         std::erase_if(track.steps, [deletedAnimation](const MixStep& step) { return step.animation == deletedAnimation; });
         for (MixStep& step : track.steps)
         {
            if (step.animation > deletedAnimation)
            {
               --step.animation;
            }
         }
      }
      std::erase_if(mix.tracks, [](const MixTrack& track) { return track.steps.empty(); });
   }
}
