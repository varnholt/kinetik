#include "core/cycle_tools.h"

#include <array>
#include <cmath>
#include <utility>

namespace
{
constexpr double epsilon = 1e-6;

bool differs(double a, double b)
{
   return std::abs(a - b) > epsilon;
}

bool differs(Vec2 a, Vec2 b)
{
   return differs(a.x, b.x) || differs(a.y, b.y);
}

bool isInIkChain(const Rig& rig, int bone)
{
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      if (std::ranges::find(ik.bones, bone) != ik.bones.end())
      {
         return true;
      }
   }
   return false;
}

Vec2 scaleRatio(Vec2 scale, Vec2 setup)
{
   return {(std::abs(setup.x) > epsilon) ? scale.x / setup.x : 1.0, (std::abs(setup.y) > epsilon) ? scale.y / setup.y : 1.0};
}

template <typename Value, typename Function>
void forEachKeys(Animation& animation, Function&& function)
{
   for (auto& [bone, t] : animation.bones)
   {
      if constexpr (std::is_same_v<Value, double>)
      {
         function(t.rotate);
      }
      else if constexpr (std::is_same_v<Value, Vec2>)
      {
         function(t.translate);
         function(t.scale);
      }
   }
   if constexpr (std::is_same_v<Value, AttachmentName>)
   {
      for (auto& [slot, keys] : animation.attachments)
      {
         function(keys);
      }
   }
   if constexpr (std::is_same_v<Value, IkValue>)
   {
      for (auto& [constraint, keys] : animation.ik)
      {
         function(keys);
      }
   }
}

// Calls `function(keys)` on every key list of the animation.
template <typename Function>
void forAllKeys(Animation& animation, Function&& function)
{
   forEachKeys<double>(animation, function);
   forEachKeys<Vec2>(animation, function);
   forEachKeys<AttachmentName>(animation, function);
   forEachKeys<IkValue>(animation, function);
}

void dropEmptyTimelines(Animation& animation)
{
   std::erase_if(animation.bones, [](const auto& entry) { return entry.second.isEmpty(); });
   std::erase_if(animation.attachments, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.ik, [](const auto& entry) { return entry.second.empty(); });
}

template <typename Value>
void keyChannel(Keys<Value>& keys, int frame, const Value& value, bool changed, KeyScope scope)
{
   if (!keys.empty() || changed || (scope == KeyScope::Everything))
   {
      setKey(keys, frame, value);
   }
}

std::string replaceWord(const std::string& name, const std::string& from, const std::string& to)
{
   const size_t at = name.find(from);
   return (at == std::string::npos) ? std::string() : name.substr(0, at) + to + name.substr(at + from.size());
}
}  // namespace

void keyBone(const Rig& rig, Animation& animation, int frame, int bone, const BoneLocal& local)
{
   const BoneData& setup = rig.bones[bone];
   const Pose current = samplePose(rig, animation, frame);
   const BoneLocal& before = current.bones[bone];
   BoneTimelines& t = animation.bones[bone];
   keyChannel(t.rotate, frame, local.rotation - setup.rotation, differs(local.rotation, before.rotation), KeyScope::ChangedOnly);
   keyChannel(t.translate, frame, local.position - setup.position, differs(local.position, before.position), KeyScope::ChangedOnly);
   keyChannel(t.scale, frame, scaleRatio(local.scale, setup.scale), differs(local.scale, before.scale), KeyScope::ChangedOnly);
   dropEmptyTimelines(animation);
}

void keyPose(const Rig& rig, Animation& animation, int frame, const Pose& pose, KeyScope scope)
{
   const Pose current = samplePose(rig, animation, frame);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const BoneData& setup = rig.bones[i];
      const BoneLocal& local = pose.bones[i];
      BoneTimelines& t = animation.bones[bone];
      if (!isInIkChain(rig, bone))
      {
         keyChannel(t.rotate, frame, local.rotation - setup.rotation, differs(local.rotation, current.bones[i].rotation), scope);
      }
      keyChannel(t.translate, frame, local.position - setup.position, differs(local.position, current.bones[i].position), scope);
      keyChannel(t.scale, frame, scaleRatio(local.scale, setup.scale), differs(local.scale, current.bones[i].scale), scope);
   }
   for (size_t i = 0; i < rig.slots.size(); ++i)
   {
      keyChannel(animation.attachments[static_cast<int>(i)], frame, pose.attachments[i], pose.attachments[i] != current.attachments[i], scope);
   }
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const bool changed = differs(pose.ik[i].mix, current.ik[i].mix) || (pose.ik[i].bendPositive != current.ik[i].bendPositive);
      keyChannel(animation.ik[static_cast<int>(i)], frame, pose.ik[i], changed, scope);
   }
   if (scope == KeyScope::ChangedOnly)
   {
      // Attachment keys only matter where the slot is animated at all.
      dropEmptyTimelines(animation);
   }
   else
   {
      std::erase_if(animation.attachments,
                    [&rig](const auto& entry)
                    {
                       const auto& keys = entry.second;
                       return std::ranges::all_of(keys, [&](const auto& k) { return k.value == rig.slots[entry.first].setupAttachment; });
                    });
      std::erase_if(animation.ik,
                    [&rig](const auto& entry)
                    {
                       const IkConstraintData& setup = rig.ikConstraints[entry.first];
                       return std::ranges::all_of(entry.second, [&](const auto& k)
                                                  { return !differs(k.value.mix, setup.mix) && (k.value.bendPositive == setup.bendPositive); });
                    });
      dropEmptyTimelines(animation);
   }
}

void removeKeysAt(Animation& animation, int frame)
{
   forAllKeys(animation, [frame](auto& keys) { removeKey(keys, frame); });
   dropEmptyTimelines(animation);
}

std::string counterpartName(const std::string& name)
{
   static const std::array<std::pair<const char*, const char*>, 6> pairs{{
      {"front", "back"},
      {"back", "front"},
      {"left", "right"},
      {"right", "left"},
      {"_l", "_r"},
      {"_r", "_l"},
   }};
   for (const auto& [from, to] : pairs)
   {
      const std::string swapped = replaceWord(name, from, to);
      if (!swapped.empty())
      {
         return swapped;
      }
   }
   return name;
}

Pose mirroredPose(const Rig& rig, const Pose& pose)
{
   Pose result = pose;
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int other = rig.findBone(counterpartName(rig.bones[i].name));
      if ((other < 0) || (other == static_cast<int>(i)))
      {
         continue;
      }
      const BoneData& mine = rig.bones[i];
      const BoneData& theirs = rig.bones[other];
      const BoneLocal& source = pose.bones[other];
      result.bones[i].rotation = mine.rotation + (source.rotation - theirs.rotation);
      result.bones[i].position = mine.position + (source.position - theirs.position);
      result.bones[i].scale = {mine.scale.x * scaleRatio(source.scale, theirs.scale).x, mine.scale.y * scaleRatio(source.scale, theirs.scale).y};
   }
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const std::string other = counterpartName(rig.ikConstraints[i].name);
      const auto it = std::ranges::find(rig.ikConstraints, other, &IkConstraintData::name);
      if (it != rig.ikConstraints.end())
      {
         result.ik[i].mix = pose.ik[it - rig.ikConstraints.begin()].mix;
      }
   }
   return result;
}

void mirrorFirstHalf(const Rig& rig, Animation& animation)
{
   const int half = animation.frameCount / 2;
   if (half < 1)
   {
      return;
   }
   std::vector<int> keyedFrames;
   for (int f = 0; f < half; ++f)
   {
      if (animation.hasKeyAt(f))
      {
         keyedFrames.push_back(f);
      }
   }
   std::vector<std::pair<int, Pose>> mirrored;
   for (int f : keyedFrames)
   {
      mirrored.emplace_back(f + half, mirroredPose(rig, samplePose(rig, animation, f)));
   }
   for (int f = half; f <= animation.frameCount; ++f)
   {
      removeKeysAt(animation, f);
   }
   for (const auto& [frame, pose] : mirrored)
   {
      keyPose(rig, animation, frame, pose, KeyScope::Everything);
   }
   closeLoop(rig, animation);
}

void closeLoop(const Rig& rig, Animation& animation)
{
   keyPose(rig, animation, animation.frameCount, samplePose(rig, animation, 0), KeyScope::ChangedOnly);
   // Keys that were equal to the setup at frame 0 still need the closing key.
   forAllKeys(animation,
              [&animation](auto& keys)
              {
                 if (!keys.empty() && (keys.back().frame < animation.frameCount))
                 {
                    setKey(keys, animation.frameCount, keys.front().value);
                 }
              });
}

void insertFrames(Animation& animation, int at, int count)
{
   forAllKeys(animation,
              [at, count](auto& keys)
              {
                 for (auto& k : keys)
                 {
                    if (k.frame >= at)
                    {
                       k.frame += count;
                    }
                 }
              });
   animation.frameCount += count;
}

void deleteFrames(Animation& animation, int at, int count)
{
   for (int f = at; f < at + count; ++f)
   {
      removeKeysAt(animation, f);
   }
   forAllKeys(animation,
              [at, count](auto& keys)
              {
                 for (auto& k : keys)
                 {
                    if (k.frame >= at + count)
                    {
                       k.frame -= count;
                    }
                 }
              });
   animation.frameCount = std::max(1, animation.frameCount - count);
}

void reverseAnimation(Animation& animation)
{
   const int end = animation.frameCount;
   forAllKeys(animation,
              [end](auto& keys)
              {
                 // Reversing swaps which key owns each segment's easing.
                 std::vector<Curve> curves;
                 for (const auto& k : keys)
                 {
                    curves.push_back(k.curve);
                 }
                 for (auto& k : keys)
                 {
                    k.frame = end - k.frame;
                 }
                 std::ranges::reverse(keys);
                 for (size_t i = 0; i + 1 < keys.size(); ++i)
                 {
                    keys[i].curve = curves[keys.size() - 2 - i];
                 }
              });
}

void moveKeys(Animation& animation, int fromFrame, int toFrame)
{
   if (fromFrame == toFrame)
   {
      return;
   }
   forAllKeys(animation,
              [fromFrame, toFrame](auto& keys)
              {
                 auto* key = findKey(keys, fromFrame);
                 if (key == nullptr)
                 {
                    return;
                 }
                 auto moved = *key;
                 removeKey(keys, fromFrame);
                 removeKey(keys, toFrame);
                 moved.frame = toFrame;
                 const auto it = std::ranges::lower_bound(keys, toFrame, {}, [](const auto& k) { return k.frame; });
                 keys.insert(it, moved);
              });
}

void setCurveAt(Animation& animation, int frame, const Curve& curve)
{
   forAllKeys(animation,
              [frame, &curve](auto& keys)
              {
                 if (auto* key = findKey(keys, frame))
                 {
                    key->curve = curve;
                 }
              });
}

Animation newCycle(const std::string& name, int frameCount, double frameMilliseconds)
{
   Animation animation;
   animation.name = name;
   animation.frameCount = std::max(1, frameCount);
   animation.frameMilliseconds = frameMilliseconds;
   return animation;
}
