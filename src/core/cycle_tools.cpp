#include "core/cycle_tools.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <utility>

namespace
{
constexpr double epsilon = 1e-6;
constexpr double fullTurn = 360.0;
constexpr double quarterTurn = 90.0;

bool differs(double a, double b)
{
   return std::abs(a - b) > epsilon;
}

bool differs(Vec2 a, Vec2 b)
{
   return differs(a.x, b.x) || differs(a.y, b.y);
}

bool differs(const Color& a, const Color& b)
{
   return differs(a.r, b.r) || differs(a.g, b.g) || differs(a.b, b.b) || differs(a.a, b.a);
}

bool differs(const VertexOffsets& a, const VertexOffsets& b)
{
   const VertexOffsets change = interpolate(a, b, 1.0);  // b, as long as the longer list
   const VertexOffsets start = interpolate(a, b, 0.0);   // a, as long as the longer list
   for (size_t i = 0; i < change.size(); ++i)
   {
      if (differs(start[i], change[i]))
      {
         return true;
      }
   }
   return false;
}

bool differs(const PathMix& a, const PathMix& b)
{
   return differs(a.rotate, b.rotate) || differs(a.x, b.x) || differs(a.y, b.y);
}

bool differs(const TransformMix& a, const TransformMix& b)
{
   return differs(a.rotate, b.rotate) || differs(a.x, b.x) || differs(a.y, b.y) || differs(a.scaleX, b.scaleX) ||
          differs(a.scaleY, b.scaleY) || differs(a.shearY, b.shearY);
}

bool differs(const IkValue& a, const IkValue& b)
{
   return differs(a.mix, b.mix) || differs(a.softness, b.softness) || (a.bendPositive != b.bendPositive) || (a.compress != b.compress) ||
          (a.stretch != b.stretch);
}

Vec2 scaleRatio(Vec2 scale, Vec2 setup)
{
   return {(std::abs(setup.x) > epsilon) ? scale.x / setup.x : 1.0, (std::abs(setup.y) > epsilon) ? scale.y / setup.y : 1.0};
}

template <typename Value>
void keyChannel(Keys<Value>& keys, int frame, const Value& value, bool changed, KeyScope scope)
{
   if (!keys.empty() || changed || (scope == KeyScope::Everything))
   {
      setKey(keys, frame, value);
   }
}

// Keys one bone's channels as offsets from its setup; `before` is the pose the keys replace.
// Bones in an IK chain leave out the rotation, which their IK target drives.
void keyBoneChannels(
   const BoneData& setup,
   BoneTimelines& timelines,
   int frame,
   const BoneLocal& local,
   const BoneLocal& before,
   KeyScope scope,
   bool includeRotation
)
{
   if (includeRotation)
   {
      keyChannel(timelines.rotate, frame, local.rotation - setup.rotation, differs(local.rotation, before.rotation), scope);
   }
   keyChannel(timelines.translate, frame, local.position - setup.position, differs(local.position, before.position), scope);
   keyChannel(timelines.scale, frame, scaleRatio(local.scale, setup.scale), differs(local.scale, before.scale), scope);
   // Most bones are never sheared: keying the full pose leaves their shear out.
   const KeyScope shearScope = differs(local.shear, setup.shear) ? scope : KeyScope::ChangedOnly;
   keyChannel(timelines.shear, frame, local.shear - setup.shear, differs(local.shear, before.shear), shearScope);
}

void keyPathChannels(PathTimelines& timelines, int frame, const PathValue& value, const PathValue& before, KeyScope scope)
{
   keyChannel(timelines.position, frame, value.position, differs(value.position, before.position), scope);
   keyChannel(timelines.spacing, frame, value.spacing, differs(value.spacing, before.spacing), scope);
   keyChannel(timelines.mix, frame, value.mix, differs(value.mix, before.mix), scope);
}

// Empties the key lists of `timelines` whose keys all equal `setup`.
void dropPathKeysEqualToSetup(PathTimelines& timelines, const PathValue& setup)
{
   auto dropIfSetup = [](auto& keys, const auto& value)
   {
      if (std::ranges::all_of(keys, [&](const auto& k) { return !differs(k.value, value); }))
      {
         keys.clear();
      }
   };
   dropIfSetup(timelines.position, setup.position);
   dropIfSetup(timelines.spacing, setup.spacing);
   dropIfSetup(timelines.mix, setup.mix);
}

// Drops attachment, IK and path key lists that only repeat the setup values.
void dropKeysEqualToSetup(const Rig& rig, Animation& animation)
{
   std::erase_if(
      animation.attachments,
      [&rig](const auto& entry)
      {
         const auto& keys = entry.second;
         return std::ranges::all_of(keys, [&](const auto& k) { return k.value == rig.slots[entry.first].setupAttachment; });
      }
   );
   std::erase_if(
      animation.ik,
      [&rig](const auto& entry)
      {
         const IkValue& setup = rig.ikConstraints[entry.first].setup;
         return std::ranges::all_of(entry.second, [&](const auto& k) { return !differs(k.value, setup); });
      }
   );
   for (auto& [constraint, timelines] : animation.paths)
   {
      dropPathKeysEqualToSetup(timelines, rig.pathConstraints[constraint].setup);
   }
   for (auto& [index, timelines] : animation.sliders)
   {
      const SliderValue& setup = rig.sliders[index].setup;
      const auto clearIfAll = [](Keys<double>& keys, double value)
      {
         if (std::ranges::all_of(keys, [value](const auto& k) { return !differs(k.value, value); }))
         {
            keys.clear();
         }
      };
      clearIfAll(timelines.frame, setup.frame);
      clearIfAll(timelines.mix, setup.mix);
   }
   std::erase_if(
      animation.transforms,
      [&rig](const auto& entry)
      {
         const TransformMix& setup = rig.transformConstraints[entry.first].setup;
         return std::ranges::all_of(entry.second, [&](const auto& k) { return !differs(k.value, setup); });
      }
   );
   std::erase_if(
      animation.colors,
      [&rig](const auto& entry)
      {
         const Color& setup = rig.slots[entry.first].color;
         return std::ranges::all_of(entry.second, [&](const auto& k) { return !differs(k.value, setup); });
      }
   );
   const DrawOrder setupOrder = setupDrawOrder(static_cast<int>(rig.slots.size()));
   if (std::ranges::all_of(animation.drawOrder, [&](const auto& k) { return k.value == setupOrder; }))
   {
      animation.drawOrder.clear();
   }
}

// Keys that mark a moment rather than hold a value: events and physics resets.
template <typename Value>
constexpr bool isMomentKeys =
   std::is_same_v<std::remove_cvref_t<Value>, Keys<EventValue>> || std::is_same_v<std::remove_cvref_t<Value>, Keys<PhysicsReset>>;

// The IK settings of a limb taken over from its counterpart. The bend, like the bones, trades
// its change from the setup pose: a counterpart flipped against its setup flips this limb
// against its own setup, so limbs rigged with opposite bends still swap correctly.
IkValue mirroredIk(const IkConstraintData& mine, const IkConstraintData& theirs, const IkValue& source)
{
   IkValue result = source;
   const bool isSourceFlipped = source.bendPositive != theirs.setup.bendPositive;
   result.bendPositive = isSourceFlipped ? !mine.setup.bendPositive : mine.setup.bendPositive;
   return result;
}

std::string replaceWord(const std::string& name, const std::string& from, const std::string& to)
{
   const size_t at = name.find(from);
   return (at == std::string::npos) ? std::string() : name.substr(0, at) + to + name.substr(at + from.size());
}

// Seen from the side, the two arms and the two legs lie behind each other and take the same poses,
// however far apart they rest. Left and right limbs, seen from the front, face each other instead.
bool isLimbOfSideView(const std::string& name)
{
   return std::ranges::any_of(
      std::array{"front", "back", "near", "far"}, [&](const char* word) { return !replaceWord(name, word, "x").empty(); }
   );
}

// How much further `theirs` is turned at rest than `mine`. Nothing for bones that point opposite
// ways: one of them was drawn from its other end, so their angles mean different things.
double restingTurn(const BoneData& mine, const BoneData& theirs)
{
   const double turn = std::remainder(theirs.rotation - mine.rotation, fullTurn);
   return (std::abs(turn) < quarterTurn) ? turn : 0.0;
}
}  // namespace

void dropEmptyTimelines(Animation& animation)
{
   std::erase_if(animation.bones, [](const auto& entry) { return entry.second.isEmpty(); });
   std::erase_if(animation.attachments, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.ik, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.paths, [](const auto& entry) { return entry.second.isEmpty(); });
   std::erase_if(animation.sliders, [](const auto& entry) { return entry.second.isEmpty(); });
   std::erase_if(animation.transforms, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.colors, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.darkColors, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.events, [](const auto& entry) { return entry.second.empty(); });
   std::erase_if(animation.physics, [](const auto& entry) { return entry.second.isEmpty(); });
   std::erase_if(animation.deforms, [](const auto& entry) { return entry.second.empty(); });
}

void keyBone(const Rig& rig, Animation& animation, int frame, int bone, const BoneLocal& local)
{
   const Pose current = samplePose(rig, animation, frame);
   keyBoneChannels(rig.bones[bone], animation.bones[bone], frame, local, current.bones[bone], KeyScope::ChangedOnly, true);
   dropEmptyTimelines(animation);
}

void keyPose(const Rig& rig, Animation& animation, int frame, const Pose& pose, KeyScope scope)
{
   const Pose current = samplePose(rig, animation, frame);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const bool isIkDriven = rig.ikConstraintContaining(bone) >= 0;
      keyBoneChannels(rig.bones[i], animation.bones[bone], frame, pose.bones[i], current.bones[i], scope, !isIkDriven);
   }
   for (size_t i = 0; (i < rig.pathConstraints.size()) && (i < pose.paths.size()); ++i)
   {
      keyPathChannels(animation.paths[static_cast<int>(i)], frame, pose.paths[i], current.paths[i], scope);
   }
   for (size_t i = 0; (i < rig.sliders.size()) && (i < pose.sliders.size()); ++i)
   {
      SliderTimelines& timelines = animation.sliders[static_cast<int>(i)];
      const SliderValue& value = pose.sliders[i];
      keyChannel(timelines.mix, frame, value.mix, differs(value.mix, current.sliders[i].mix), scope);
      // A driven slider takes its frame from the bone: keys would do nothing.
      if (!rig.sliders[i].isDrivenByBone())
      {
         keyChannel(timelines.frame, frame, value.frame, differs(value.frame, current.sliders[i].frame), scope);
      }
   }
   for (size_t i = 0; (i < rig.transformConstraints.size()) && (i < pose.transforms.size()); ++i)
   {
      keyChannel(
         animation.transforms[static_cast<int>(i)], frame, pose.transforms[i], differs(pose.transforms[i], current.transforms[i]), scope
      );
   }
   for (size_t i = 0; i < rig.slots.size(); ++i)
   {
      keyChannel(
         animation.attachments[static_cast<int>(i)], frame, pose.attachments[i], pose.attachments[i] != current.attachments[i], scope
      );
   }
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      keyChannel(animation.ik[static_cast<int>(i)], frame, pose.ik[i], differs(pose.ik[i], current.ik[i]), scope);
   }
   for (size_t i = 0; (i < rig.slots.size()) && (i < pose.colors.size()); ++i)
   {
      keyChannel(animation.colors[static_cast<int>(i)], frame, pose.colors[i], differs(pose.colors[i], current.colors[i]), scope);
   }
   for (size_t i = 0; (i < pose.darkColors.size()) && (i < current.darkColors.size()); ++i)
   {
      if (pose.darkColors[i] && current.darkColors[i])
      {
         const bool isChanged = differs(*pose.darkColors[i], *current.darkColors[i]);
         keyChannel(animation.darkColors[static_cast<int>(i)], frame, *pose.darkColors[i], isChanged, scope);
      }
   }
   if (pose.drawOrder.size() == rig.slots.size())
   {
      keyChannel(animation.drawOrder, frame, pose.drawOrder, pose.drawOrder != current.drawOrder, scope);
   }
   for (const auto& [target, offsets] : pose.deforms)
   {
      const auto before = current.deforms.find(target);
      const bool changed = differs(offsets, (before != current.deforms.end()) ? before->second : VertexOffsets{});
      if (changed || animation.deforms.contains(target))
      {
         keyChannel(animation.deforms[target], frame, offsets, changed, scope);
      }
   }
   if (scope == KeyScope::Everything)
   {
      // Keying everything also keys untouched slots and IK; lists that never leave the setup add nothing.
      dropKeysEqualToSetup(rig, animation);
   }
   dropEmptyTimelines(animation);
}

void removeKeysAt(Animation& animation, int frame)
{
   forEachKeyList(animation, [frame](auto& keys) { removeKey(keys, frame); });
   dropEmptyTimelines(animation);
}

std::string counterpartName(const std::string& name)
{
   static const std::array<std::pair<const char*, const char*>, 8> pairs{{
      {"front", "back"},
      {"back", "front"},
      {"near", "far"},
      {"far", "near"},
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
      result.bones[i].scale = {
         mine.scale.x * scaleRatio(source.scale, theirs.scale).x, mine.scale.y * scaleRatio(source.scale, theirs.scale).y
      };
      result.bones[i].shear = mine.shear + (source.shear - theirs.shear);
      if (isLimbOfSideView(mine.name))
      {
         result.bones[i].rotation += restingTurn(mine, theirs);
         // A foot lands where the other one did, so both steps are equally long.
         if (rig.isIkTarget(static_cast<int>(i)) && (mine.parent == theirs.parent))
         {
            result.bones[i].position.x = source.position.x;
         }
      }
   }
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const int other = rig.findIkConstraint(counterpartName(rig.ikConstraints[i].name));
      if (other >= 0)
      {
         result.ik[i] = mirroredIk(rig.ikConstraints[i], rig.ikConstraints[other], pose.ik[other]);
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
   // The second step fires the same events as the first (a footstep for the other foot).
   for (auto& [event, keys] : animation.events)
   {
      const Keys<EventValue> firstHalf = keys;
      for (const auto& key : firstHalf)
      {
         if (key.frame < half)
         {
            setKey(keys, key.frame + half, key.value);
         }
      }
   }
   closeLoop(rig, animation);
}

void closeLoop(const Rig& rig, Animation& animation)
{
   keyPose(rig, animation, animation.frameCount, samplePose(rig, animation, 0), KeyScope::ChangedOnly);
   // Keys that were equal to the setup at frame 0 still need the closing key. Events and physics
   // resets are left out: the loop end is frame 0 again, they would happen twice.
   forEachKeyList(
      animation,
      [&animation](auto& keys)
      {
         if constexpr (isMomentKeys<decltype(keys)>)
         {
            return;
         }
         else if (!keys.empty() && (keys.back().frame < animation.frameCount))
         {
            setKey(keys, animation.frameCount, keys.front().value);
         }
      }
   );
}

void insertFrames(Animation& animation, int at, int count)
{
   forEachKeyList(
      animation,
      [at, count](auto& keys)
      {
         for (auto& k : keys)
         {
            if (k.frame >= at)
            {
               k.frame += count;
            }
         }
      }
   );
   animation.frameCount += count;
}

void deleteFrames(Animation& animation, int at, int count)
{
   for (int f = at; f < at + count; ++f)
   {
      removeKeysAt(animation, f);
   }
   forEachKeyList(
      animation,
      [at, count](auto& keys)
      {
         for (auto& k : keys)
         {
            if (k.frame >= at + count)
            {
               k.frame -= count;
            }
         }
      }
   );
   animation.frameCount = std::max(1, animation.frameCount - count);
}

void reverseAnimation(Animation& animation)
{
   const int end = animation.frameCount;
   forEachKeyList(
      animation,
      [end](auto& keys)
      {
         // Reversing swaps which key owns each segment's easing.
         std::vector<std::pair<Curve, std::optional<Curve>>> curves;
         for (const auto& k : keys)
         {
            curves.emplace_back(k.curve, k.curveY);
         }
         for (auto& k : keys)
         {
            k.frame = end - k.frame;
         }
         std::ranges::reverse(keys);
         for (size_t i = 0; i + 1 < keys.size(); ++i)
         {
            std::tie(keys[i].curve, keys[i].curveY) = curves[keys.size() - 2 - i];
         }
      }
   );
}

void setCurveAt(Animation& animation, int frame, const Curve& curve)
{
   forEachKeyList(
      animation,
      [frame, &curve](auto& keys)
      {
         if (auto* key = findKey(keys, frame))
         {
            key->curve = curve;
            key->curveY.reset();
         }
      }
   );
}

Animation newCycle(const std::string& name, int frameCount, double frameMilliseconds)
{
   Animation animation;
   animation.name = name;
   animation.frameCount = std::max(1, frameCount);
   animation.frameMilliseconds = frameMilliseconds;
   return animation;
}
