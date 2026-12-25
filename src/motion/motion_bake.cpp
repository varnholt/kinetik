#include "motion/motion_bake.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "motion/body_measures.h"
#include "motion/key_reduction.h"

namespace
{
// A cycle shorter than this is jitter, not a walk or a breath.
constexpr double shortestLoopSeconds = 0.3;
// A match this close to the best one counts as just as good; the earliest of them is one cycle.
constexpr double loopMatchSlack = 1.3;
constexpr double loopMatchFloor = 0.02;
constexpr double cleanLoopMismatch = 0.15;
// A full cycle comes about twice as late as a half one; a deeper valley must be clearly deeper.
constexpr double fullCycleReach = 2.3;
constexpr double deeperValley = 0.8;
// A pose kept this closely (in torso lengths) for at least this long is held: the person stands.
constexpr double heldMismatch = 0.03;
constexpr double shortestHoldSeconds = 0.15;
// A cycle has gone this share of the way to its farthest pose before it can return.
constexpr double leftStartShare = 0.5;
// The mismatch given when there is no cycle: far from clean.
constexpr double noCycleMismatch = 1.0;

constexpr Joint loopJoints[] = {
   Joint::HeadTop,
   Joint::LeftElbow,
   Joint::RightElbow,
   Joint::LeftWrist,
   Joint::RightWrist,
   Joint::LeftKnee,
   Joint::RightKnee,
   Joint::LeftAnkle,
   Joint::RightAnkle,
};

// Rotations add up turn by turn instead of jumping at +-180, so keys never spin the long way.
double continuing(double previous, double degrees)
{
   return previous + wrapDegrees(degrees - previous);
}

struct Samples
{
   std::map<int, std::vector<double>> rotations;  // by bone, offsets from the setup pose
   std::map<int, std::vector<Vec2>> positions;    // by bone, offsets from the setup pose
   std::map<int, std::vector<IkValue>> ik;        // by constraint
};

void record(const Rig& rig, const RetargetPlan& plan, const Pose& pose, Samples& samples)
{
   for (const int bone : plan.turnedBones)
   {
      std::vector<double>& values = samples.rotations[bone];
      const double offset = pose.bones[bone].rotation - rig.bones[bone].rotation;
      values.push_back(values.empty() ? wrapDegrees(offset) : continuing(values.back(), offset));
   }
   for (const int bone : plan.movedBones)
   {
      samples.positions[bone].push_back(pose.bones[bone].position - rig.bones[bone].position);
   }
   for (const int constraint : plan.ikConstraints)
   {
      samples.ik[constraint].push_back(pose.ik[constraint]);
   }
}

Samples sampleClip(const Rig& rig, const RetargetPlan& plan, const BodyTrack& track, double framesPerSecond, int lastFrame)
{
   Samples samples;
   Pose previous = setupPose(rig);
   for (int frame = 0; frame <= lastFrame; ++frame)
   {
      const double seconds = std::min(plan.startSeconds + frame / framesPerSecond, plan.endSeconds);
      previous = retargetPose(rig, plan, bodyAt(track, seconds), seconds, previous);
      record(rig, plan, previous, samples);
   }
   return samples;
}

// The loop's last frame shows the first pose again, so the cycle closes without a jump.
void closeLoop(Samples& samples)
{
   for (auto& [bone, values] : samples.rotations)
   {
      values.back() = values.front();
   }
   for (auto& [bone, values] : samples.positions)
   {
      values.back() = values.front();
   }
   for (auto& [constraint, values] : samples.ik)
   {
      values.back() = values.front();
   }
}

// True if a channel never leaves the setup pose by more than the tolerance: it needs no keys.
bool staysAtSetup(const std::vector<double>& offsets, double tolerance)
{
   return std::ranges::all_of(offsets, [&](double v) { return std::abs(v) <= tolerance; });
}

bool staysAtSetup(const std::vector<Vec2>& offsets, double tolerance)
{
   return std::ranges::all_of(offsets, [&](Vec2 v) { return lengthOf(v) <= tolerance; });
}

template <typename Value>
void keyReduced(Keys<Value>& keys, const std::vector<Value>& values, double tolerance)
{
   keys = easedKeys(std::span<const Value>(values), tolerance);
}

// Elbows and knees switch sides at once, so their keys hold until the next one.
void keyBendChanges(Keys<IkValue>& keys, const std::vector<IkValue>& values)
{
   for (const int frame : framesOfChange(values))
   {
      keys.push_back({frame, values[static_cast<size_t>(frame)], {CurveType::Stepped}});
   }
}

void keySamples(const Rig& rig, const RetargetPlan& plan, const Samples& samples, double detail, Animation& animation)
{
   // positions allow what such a turn moves the end of a leg
   const double degrees = toleranceDegrees(detail);
   const double distance = plan.bodyLength * degreesToRadians(degrees);
   for (const auto& [bone, values] : samples.rotations)
   {
      if (!staysAtSetup(values, degrees))
      {
         keyReduced(animation.bones[bone].rotate, values, degrees);
      }
   }
   for (const auto& [bone, values] : samples.positions)
   {
      if (!staysAtSetup(values, distance))
      {
         keyReduced(animation.bones[bone].translate, values, distance);
      }
   }
   for (const auto& [constraint, values] : samples.ik)
   {
      const IkValue& setup = rig.ikConstraints[constraint].setup;
      if (std::ranges::any_of(values, [&](const IkValue& v) { return v != setup; }))
      {
         keyBendChanges(animation.ik[constraint], values);
      }
   }
}

// The pose of a moment as positions around the hips, in torso lengths: comparable across a clip.
std::vector<Vec2> poseShape(const BodyFrame& body, double torso)
{
   std::vector<Vec2> shape;
   const Vec2 hips = jointPosition(body, Joint::HipCentre);
   for (const Joint joint : loopJoints)
   {
      shape.push_back((jointPosition(body, joint) - hips) * (1.0 / torso));
   }
   return shape;
}

double shapeDistance(const std::vector<Vec2>& a, const std::vector<Vec2>& b)
{
   double sum = 0;
   for (size_t i = 0; i < a.size(); ++i)
   {
      sum += lengthOf(a[i] - b[i]);
   }
   return sum / static_cast<double>(a.size());
}
}  // namespace

Animation bakeMotion(const Rig& rig, const RetargetPlan& plan, const BodyTrack& track, const BakeSettings& settings)
{
   Animation animation;
   animation.name = settings.name;
   animation.frameMilliseconds = frameMillisecondsAt(settings.framesPerSecond);
   animation.facesRight = plan.rigFacesRight;
   const double duration = plan.endSeconds - plan.startSeconds;
   const int lastFrame = std::max(1, static_cast<int>(std::lround(duration * settings.framesPerSecond)));
   animation.frameCount = settings.isLoop ? lastFrame : lastFrame + 1;
   animation.loopMode = settings.isLoop ? LoopMode::Loop : LoopMode::Once;

   Samples samples = sampleClip(rig, plan, inScene(track), settings.framesPerSecond, lastFrame);
   if (settings.isLoop)
   {
      closeLoop(samples);
   }
   keySamples(rig, plan, samples, settings.detail, animation);
   return animation;
}

LoopMatch findLoop(const BodyTrack& track, double startSeconds, double endSeconds)
{
   const double torso = std::max(measureBody(track).torso, 1.0);
   const double step = 1.0 / track.framesPerSecond;
   const auto shapeAt = [&](double t) { return poseShape(bodyAt(track, t), torso); };

   // a held first pose: start where the person sets off
   const std::vector<Vec2> first = shapeAt(startSeconds);
   double moving = startSeconds;
   while ((moving + step <= endSeconds) && (shapeDistance(first, shapeAt(moving + step)) < heldMismatch))
   {
      moving += step;
   }
   if (moving - startSeconds >= shortestHoldSeconds)
   {
      startSeconds = moving;
   }

   const std::vector<Vec2> start = shapeAt(startSeconds);
   std::vector<LoopMatch> moments;
   for (double t = startSeconds + step; t <= endSeconds + step * 0.5; t += step)
   {
      const double seconds = std::min(t, endSeconds);
      moments.push_back({startSeconds, seconds, shapeDistance(start, shapeAt(seconds))});
   }
   const double farthest = moments.empty() ? 0.0 : std::ranges::max_element(moments, {}, &LoopMatch::mismatch)->mismatch;
   if (farthest < heldMismatch)
   {
      return {startSeconds, endSeconds, noCycleMismatch, false};
   }
   // the cycle returns only after it has gone at least halfway to its farthest pose
   std::vector<LoopMatch> candidates;
   bool hasLeftStart = false;
   for (const LoopMatch& moment : moments)
   {
      hasLeftStart = hasLeftStart || (moment.mismatch > farthest * leftStartShare);
      if (hasLeftStart && (moment.endSeconds >= startSeconds + shortestLoopSeconds))
      {
         candidates.push_back(moment);
      }
   }
   if (candidates.empty())
   {
      return {startSeconds, endSeconds, noCycleMismatch, false};
   }
   // Valleys of the mismatch are moments that look like the start. The first clean one may be
   // half a walk cycle (the other leg in front looks much alike from the side): a clearly deeper
   // valley a little later is the full cycle.
   const double best = std::ranges::min_element(candidates, {}, &LoopMatch::mismatch)->mismatch;
   const double goodEnough = std::max(cleanLoopMismatch, best * loopMatchSlack + loopMatchFloor);
   std::optional<LoopMatch> chosen;
   double searchUntil = endSeconds;
   for (size_t i = 0; i < candidates.size(); ++i)
   {
      const LoopMatch& c = candidates[i];
      const bool isValley = ((i == 0) || (c.mismatch <= candidates[i - 1].mismatch)) &&
                            ((i + 1 == candidates.size()) || (c.mismatch <= candidates[i + 1].mismatch));
      if (!isValley || (c.mismatch > goodEnough) || (c.endSeconds > searchUntil))
      {
         continue;
      }
      if (!chosen)
      {
         chosen = c;
         searchUntil = startSeconds + (c.endSeconds - startSeconds) * fullCycleReach;
      }
      else if (c.mismatch < chosen->mismatch * deeperValley)
      {
         chosen = c;
      }
   }
   return chosen.value_or(*std::ranges::min_element(candidates, {}, &LoopMatch::mismatch));
}

bool isCleanLoop(const LoopMatch& match)
{
   return match.mismatch < cleanLoopMismatch;
}

namespace
{
template <typename Value>
void replaceRange(Keys<Value>& target, const Keys<Value>& source, int atFrame, int lastFrame)
{
   std::erase_if(target, [&](const Key<Value>& k) { return (k.frame >= atFrame) && (k.frame <= atFrame + lastFrame); });
   for (const Key<Value>& key : source)
   {
      setKey(target, atFrame + key.frame, key.value);
      findKey(target, atFrame + key.frame)->curve = key.curve;
   }
}
}  // namespace

void placeMotion(Animation& target, const Animation& motion, int atFrame)
{
   const int lastFrame = motion.lastKeyFrame();
   for (const auto& [bone, timelines] : motion.bones)
   {
      BoneTimelines& into = target.bones[bone];
      if (!timelines.rotate.empty())
      {
         replaceRange(into.rotate, timelines.rotate, atFrame, lastFrame);
      }
      if (!timelines.translate.empty())
      {
         replaceRange(into.translate, timelines.translate, atFrame, lastFrame);
      }
      if (!timelines.scale.empty())
      {
         replaceRange(into.scale, timelines.scale, atFrame, lastFrame);
      }
   }
   for (const auto& [constraint, keys] : motion.ik)
   {
      replaceRange(target.ik[constraint], keys, atFrame, lastFrame);
   }
   const int needed = atFrame + lastFrame + ((target.loopMode == LoopMode::Loop) ? 0 : 1);
   target.frameCount = std::max(target.frameCount, needed);
}

int keyCount(const Animation& animation)
{
   int count = 0;
   forEachKeyList(animation, [&](const auto& keys) { count += static_cast<int>(keys.size()); });
   return count;
}
