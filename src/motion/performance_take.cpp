#include "motion/performance_take.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

#include "motion/key_reduction.h"
#include "motion/motion_smoothing.h"

namespace
{
// The length of a typical arm in rig units: a position tolerance allows what a turn by the
// rotation tolerance moves its end.
constexpr double referenceReach = 50.0;
// Changes smaller than this are rounding, not a drag.
constexpr double unchangedDegrees = 1e-3;
constexpr double unchangedDistance = 1e-3;
// At full smoothing a value at rest is steadied down to this cutoff; at none it is left alone.
constexpr double steadiestCutoffHz = 1.0;
// How quickly the smoothing gives way while a value moves fast, at no smoothing.
constexpr double loosestSpeedFactor = 0.5;

// What a take changed of one bone.
struct ChangedChannels
{
   bool rotate = false;
   bool translate = false;
};

// One bone's take on every frame from its first to its last recorded one; frames the playback
// skipped are filled in between their neighbours.
std::vector<BoneLocal> continuousFrames(const std::map<int, BoneLocal>& frames)
{
   std::vector<BoneLocal> result;
   const int first = frames.begin()->first;
   const int last = frames.rbegin()->first;
   auto next = frames.begin();
   auto previous = next;
   for (int frame = first; frame <= last; ++frame)
   {
      if (next->first == frame)
      {
         result.push_back(next->second);
         previous = next;
         ++next;
         continue;
      }
      const double t = static_cast<double>(frame - previous->first) / static_cast<double>(next->first - previous->first);
      BoneLocal between;
      between.position = interpolate(previous->second.position, next->second.position, t);
      between.rotation = interpolate(previous->second.rotation, next->second.rotation, t);
      between.scale = interpolate(previous->second.scale, next->second.scale, t);
      result.push_back(between);
   }
   return result;
}

ChangedChannels changedChannels(const Rig& rig, const Animation& animation, int bone, const std::map<int, BoneLocal>& frames)
{
   ChangedChannels changed;
   for (const auto& [frame, local] : frames)
   {
      const BoneLocal keyed = samplePose(rig, animation, frame).bones[static_cast<size_t>(bone)];
      changed.rotate = changed.rotate || (std::abs(wrapDegrees(local.rotation - keyed.rotation)) > unchangedDegrees);
      changed.translate = changed.translate || (lengthOf(local.position - keyed.position) > unchangedDistance);
   }
   return changed;
}

std::vector<double> smoothed(const std::vector<double>& values, double smoothing, double samplesPerSecond)
{
   if ((smoothing <= 0) || (values.size() < 3))
   {
      return values;
   }
   const double nyquistHz = samplesPerSecond / 2.0;
   OneEuroFilter::Settings settings;
   settings.minimumCutoffHz = nyquistHz * std::pow(steadiestCutoffHz / nyquistHz, std::min(smoothing, 1.0));
   settings.speedFactor = loosestSpeedFactor * (1.0 - std::min(smoothing, 1.0));
   return smoothWithoutLag(values, settings, samplesPerSecond);
}

std::vector<Vec2> smoothed(const std::vector<Vec2>& values, double smoothing, double samplesPerSecond)
{
   std::vector<double> xs;
   std::vector<double> ys;
   for (const Vec2 v : values)
   {
      xs.push_back(v.x);
      ys.push_back(v.y);
   }
   xs = smoothed(xs, smoothing, samplesPerSecond);
   ys = smoothed(ys, smoothing, samplesPerSecond);
   std::vector<Vec2> result;
   for (size_t i = 0; i < values.size(); ++i)
   {
      result.push_back({xs[i], ys[i]});
   }
   return result;
}

// The frames a recording replaces and the animation's length, which bounds them.
struct RecordedRange
{
   int first = 0;
   int last = 0;
   int frameCount = 0;
   bool closesLoop = false;  // the take covers the whole loop
};

// The frames between the first and the last of `frames` (keyed by frame number).
template <typename Value>
RecordedRange recordedRange(const Animation& animation, const std::map<int, Value>& frames)
{
   RecordedRange range{frames.begin()->first, frames.rbegin()->first, animation.frameCount};
   range.closesLoop = (animation.loopMode == LoopMode::Loop) && (range.first == 0) && (range.last >= animation.frameCount - 1);
   return range;
}

// Replaces the keys of `range` with the fewest of `values` (one per frame of the range) that
// stay within `tolerance`. The motion just outside the range stays as it was keyed.
template <typename Value>
int replaceRange(Keys<Value>& keys, const RecordedRange& range, const std::vector<Value>& values, double tolerance)
{
   const Value rest{};
   const auto keyedAt = [&](int frame) { return sampleKeys(keys, frame).value_or(rest); };
   std::optional<Value> before;
   std::optional<Value> after;
   if (!range.closesLoop)
   {
      if (range.first > 0)
      {
         before = keyedAt(range.first - 1);
      }
      if (range.last < range.frameCount)
      {
         after = keyedAt(range.last + 1);
      }
   }
   const int lastReplaced = range.closesLoop ? range.frameCount : range.last;
   std::erase_if(keys, [&](const Key<Value>& key) { return (key.frame >= range.first) && (key.frame <= lastReplaced); });
   const auto keyLinear = [&](int frame, const Value& value)
   {
      setKey(keys, frame, value);
      Key<Value>* key = findKey(keys, frame);
      key->curve = {};
      key->curveY.reset();
   };
   if (before && (findKey(keys, range.first - 1) == nullptr))
   {
      keyLinear(range.first - 1, *before);
   }
   if (after && (findKey(keys, range.last + 1) == nullptr))
   {
      keyLinear(range.last + 1, *after);
   }
   int written = 0;
   for (const int index : framesToKeep(std::span<const Value>(values), tolerance))
   {
      keyLinear(range.first + index, values[static_cast<size_t>(index)]);
      ++written;
   }
   if (range.closesLoop)
   {
      keyLinear(range.frameCount, values.front());
      ++written;
   }
   return written;
}

// One IK constraint's take on every frame from its first to its last recorded one; a frame the
// playback skipped holds the setting before it.
std::vector<IkValue> continuousSettings(const std::map<int, IkValue>& frames)
{
   std::vector<IkValue> result;
   auto next = frames.begin();
   IkValue held = next->second;
   for (int frame = frames.begin()->first; frame <= frames.rbegin()->first; ++frame)
   {
      if ((next != frames.end()) && (next->first == frame))
      {
         held = next->second;
         ++next;
      }
      result.push_back(held);
   }
   return result;
}

bool changesIk(const Rig& rig, const Animation& animation, int constraint, const std::map<int, IkValue>& frames)
{
   return std::ranges::any_of(
      frames, [&](const auto& entry) { return samplePose(rig, animation, entry.first).ik[static_cast<size_t>(constraint)] != entry.second; }
   );
}

// Replaces the IK keys of `range` with held keys where `values` (one per frame of the range)
// change. The setting just outside the range stays as it was keyed.
int replaceIkRange(const Rig& rig, Animation& animation, int constraint, const RecordedRange& range, const std::vector<IkValue>& values)
{
   const auto keyedAt = [&](int frame) { return samplePose(rig, animation, frame).ik[static_cast<size_t>(constraint)]; };
   std::optional<IkValue> after;
   if (!range.closesLoop && (range.last < range.frameCount))
   {
      after = keyedAt(range.last + 1);
   }
   Keys<IkValue>& keys = animation.ik[constraint];
   const int lastReplaced = range.closesLoop ? range.frameCount : range.last;
   std::erase_if(keys, [&](const Key<IkValue>& key) { return (key.frame >= range.first) && (key.frame <= lastReplaced); });
   const auto keyHeld = [&](int frame, const IkValue& value)
   {
      setKey(keys, frame, value);
      findKey(keys, frame)->curve = {CurveType::Stepped};
   };
   if (after && (findKey(keys, range.last + 1) == nullptr))
   {
      keyHeld(range.last + 1, *after);
   }
   int written = 0;
   for (const int index : framesOfChange(values))
   {
      keyHeld(range.first + index, values[static_cast<size_t>(index)]);
      ++written;
   }
   if (range.closesLoop)
   {
      keyHeld(range.frameCount, values.front());
      ++written;
   }
   return written;
}
}  // namespace

void PerformanceTake::capture(int frame, const Pose& pose, const std::vector<int>& draggedBones, const std::vector<int>& ikConstraints)
{
   for (const int bone : draggedBones)
   {
      bones[bone][frame] = pose.bones[static_cast<size_t>(bone)];
   }
   for (const int constraint : ikConstraints)
   {
      ik[constraint][frame] = pose.ik[static_cast<size_t>(constraint)];
   }
}

double positionTolerance(double degrees)
{
   return referenceReach * degreesToRadians(degrees);
}

int writeTake(const Rig& rig, Animation& animation, const PerformanceTake& take, const TakeCleanup& cleanup)
{
   const double degrees = toleranceDegrees(cleanup.detail);
   const double distance = positionTolerance(degrees);
   const double samplesPerSecond = framesPerSecond(animation.frameMilliseconds);
   // channels are judged against the animation as it was before any of the take was written
   std::map<int, ChangedChannels> changes;
   for (const auto& [bone, frames] : take.bones)
   {
      changes[bone] = changedChannels(rig, animation, bone, frames);
   }
   std::map<int, bool> ikChanges;
   for (const auto& [constraint, frames] : take.ik)
   {
      ikChanges[constraint] = changesIk(rig, animation, constraint, frames);
   }
   int written = 0;
   for (const auto& [constraint, frames] : take.ik)
   {
      if (!frames.empty() && ikChanges[constraint])
      {
         written += replaceIkRange(rig, animation, constraint, recordedRange(animation, frames), continuousSettings(frames));
      }
   }
   for (const auto& [bone, frames] : take.bones)
   {
      const ChangedChannels changed = changes[bone];
      if (frames.empty() || (!changed.rotate && !changed.translate))
      {
         continue;
      }
      const RecordedRange range = recordedRange(animation, frames);
      const BoneData& setup = rig.bones[static_cast<size_t>(bone)];
      const std::vector<BoneLocal> locals = continuousFrames(frames);
      BoneTimelines& timelines = animation.bones[bone];
      if (changed.rotate)
      {
         std::vector<double> offsets;
         for (const BoneLocal& local : locals)
         {
            const double offset = local.rotation - setup.rotation;
            // turn by turn, so a key never spins the long way round
            offsets.push_back(offsets.empty() ? offset : (offsets.back() + wrapDegrees(offset - offsets.back())));
         }
         written += replaceRange(timelines.rotate, range, smoothed(offsets, cleanup.smoothing, samplesPerSecond), degrees);
      }
      if (changed.translate)
      {
         std::vector<Vec2> offsets;
         for (const BoneLocal& local : locals)
         {
            offsets.push_back(local.position - setup.position);
         }
         written += replaceRange(timelines.translate, range, smoothed(offsets, cleanup.smoothing, samplesPerSecond), distance);
      }
   }
   return written;
}
