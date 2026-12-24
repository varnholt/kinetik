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

// What one track sets, and how strongly (0 where none of its animations keys a value).
struct TrackPose
{
   Pose pose;
   std::vector<double> rotateWeights;               // by bone
   std::vector<double> translateWeights;            // by bone
   std::vector<double> scaleWeights;                // by bone
   std::vector<double> shearWeights;                // by bone
   std::vector<double> attachmentWeights;           // by slot
   std::vector<double> ikWeights;                   // by IK constraint
   std::vector<double> pathWeights;                 // by path constraint
   std::vector<double> transformWeights;            // by transform constraint
   std::vector<double> colorWeights;                // by slot
   std::map<DeformTarget, double> sequenceWeights;  // sequence pictures the track shows an image of
   double drawOrderWeight = 0;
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

TrackPose sampleAnimation(const Rig& rig, const Animation& animation, double seconds)
{
   // With the sway of the physics constraints, as the animation plays on its own.
   TrackPose sampled{.pose = framePose(rig, animation, frameAt(animation, seconds))};
   sampled.rotateWeights.assign(rig.bones.size(), 0.0);
   sampled.translateWeights.assign(rig.bones.size(), 0.0);
   sampled.scaleWeights.assign(rig.bones.size(), 0.0);
   sampled.shearWeights.assign(rig.bones.size(), 0.0);
   sampled.attachmentWeights.assign(rig.slots.size(), 0.0);
   sampled.ikWeights.assign(rig.ikConstraints.size(), 0.0);
   sampled.pathWeights.assign(rig.pathConstraints.size(), 0.0);
   sampled.transformWeights.assign(rig.transformConstraints.size(), 0.0);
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
   for (const int bone : swayingBones(rig, animation))
   {
      sampled.rotateWeights[bone] = sampled.translateWeights[bone] = sampled.scaleWeights[bone] = sampled.shearWeights[bone] = 1.0;
   }
   for (const auto& [slot, keys] : animation.attachments)
   {
      if (slot < static_cast<int>(rig.slots.size()))
      {
         sampled.attachmentWeights[slot] = keyedWeight(!keys.empty());
      }
   }
   for (const auto& [slot, keys] : animation.colors)
   {
      if (slot < static_cast<int>(rig.slots.size()))
      {
         sampled.colorWeights[slot] = keyedWeight(!keys.empty());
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
   }
   mixWeights(from.drawOrderWeight, to.drawOrderWeight, mixed.drawOrderWeight, share);
   if (share < switchThreshold)
   {
      mixed.pose.drawOrder = from.pose.drawOrder;
   }
   mixed.pose.deforms = blendDeforms(from.pose.deforms, to.pose.deforms, progress);
   return mixed;
}

// What `track` sets at `seconds`, or nothing when it has no playable step.
std::optional<TrackPose> sampleTrack(const Rig& rig, const std::vector<Animation>& animations, const MixTrack& track, double seconds)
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
      result = sampleAnimation(rig, animations[step.animation], intoStep);
      if ((previous != nullptr) && (intoStep < step.mixSeconds))
      {
         const TrackPose fading = sampleAnimation(rig, animations[previous->animation], seconds - previousStart);
         result = crossfade(fading, *result, intoStep / step.mixSeconds);
      }
      previous = &step;
      previousStart = stepStart;
      stepStart += playthroughSeconds(animations[step.animation]);
   }
   return result;
}

// Lays `upper` over `lower`, each value by its weight times `alpha`.
void layer(Pose& lower, const TrackPose& upper, double alpha)
{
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
}  // namespace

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
   Pose pose = setupPose(rig);
   for (const MixTrack& track : tracks)
   {
      if (const auto sampled = sampleTrack(rig, animations, track, seconds))
      {
         layer(pose, *sampled, track.alpha);
      }
   }
   return pose;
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
