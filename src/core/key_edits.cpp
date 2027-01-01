#include "core/key_edits.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <type_traits>
#include <utility>

#include "core/cycle_tools.h"

namespace
{
// The channels of physicsProperties, in their order.
constexpr std::array<Channel, physicsProperties.size()> physicsChannels{
   Channel::PhysicsInertia,
   Channel::PhysicsStrength,
   Channel::PhysicsDamping,
   Channel::PhysicsMass,
   Channel::PhysicsWind,
   Channel::PhysicsGravity,
   Channel::PhysicsMix
};

// Calls `visit(channel, target, keys)` on every key list of `animation`.
template <typename AnimationType, typename Visit>
void forEachChannel(AnimationType& animation, Visit&& visit)
{
   for (auto& [bone, timelines] : animation.bones)
   {
      visit(Channel::Rotate, bone, timelines.rotate);
      visit(Channel::Translate, bone, timelines.translate);
      visit(Channel::Scale, bone, timelines.scale);
      visit(Channel::Shear, bone, timelines.shear);
   }
   for (auto& [slot, keys] : animation.attachments)
   {
      visit(Channel::Attachment, slot, keys);
   }
   for (auto& [constraint, keys] : animation.ik)
   {
      visit(Channel::Ik, constraint, keys);
   }
   for (auto& [constraint, timelines] : animation.paths)
   {
      visit(Channel::PathPosition, constraint, timelines.position);
      visit(Channel::PathSpacing, constraint, timelines.spacing);
      visit(Channel::PathMix, constraint, timelines.mix);
   }
   for (auto& [slider, timelines] : animation.sliders)
   {
      visit(Channel::SliderFrame, slider, timelines.frame);
      visit(Channel::SliderMix, slider, timelines.mix);
   }
   for (auto& [constraint, keys] : animation.transforms)
   {
      visit(Channel::TransformMix, constraint, keys);
   }
   for (auto& [slot, keys] : animation.colors)
   {
      visit(Channel::Color, slot, keys);
   }
   for (auto& [slot, keys] : animation.darkColors)
   {
      visit(Channel::DarkColor, slot, keys);
   }
   if (!animation.drawOrder.empty())
   {
      visit(Channel::DrawOrder, 0, animation.drawOrder);
   }
   for (auto& [event, keys] : animation.events)
   {
      visit(Channel::Event, event, keys);
   }
   for (auto& [target, keys] : animation.deforms)
   {
      visit(Channel::Deform, target.slot, keys);
   }
   for (auto& [target, keys] : animation.sequences)
   {
      visit(Channel::Sequence, target.slot, keys);
   }
   for (auto& [constraint, timelines] : animation.physics)
   {
      for (size_t p = 0; p < physicsProperties.size(); ++p)
      {
         visit(physicsChannels[p], constraint, timelines.*(physicsProperties[p].keys));
      }
      visit(Channel::PhysicsReset, constraint, timelines.resets);
   }
}

// Calls `visit(keys)` on one key list of `animation`, creating it when it does not exist yet.
template <typename Visit>
void visitChannel(Animation& animation, Channel channel, int target, Visit&& visit)
{
   switch (channel)
   {
      case Channel::Rotate:
         visit(animation.bones[target].rotate);
         return;
      case Channel::Translate:
         visit(animation.bones[target].translate);
         return;
      case Channel::Scale:
         visit(animation.bones[target].scale);
         return;
      case Channel::Shear:
         visit(animation.bones[target].shear);
         return;
      case Channel::Attachment:
         visit(animation.attachments[target]);
         return;
      case Channel::Ik:
         visit(animation.ik[target]);
         return;
      case Channel::PathPosition:
         visit(animation.paths[target].position);
         return;
      case Channel::PathSpacing:
         visit(animation.paths[target].spacing);
         return;
      case Channel::PathMix:
         visit(animation.paths[target].mix);
         return;
      case Channel::SliderFrame:
         visit(animation.sliders[target].frame);
         return;
      case Channel::SliderMix:
         visit(animation.sliders[target].mix);
         return;
      case Channel::TransformMix:
         visit(animation.transforms[target]);
         return;
      case Channel::Color:
         visit(animation.colors[target]);
         return;
      case Channel::DarkColor:
         visit(animation.darkColors[target]);
         return;
      case Channel::DrawOrder:
         visit(animation.drawOrder);
         return;
      case Channel::Event:
         visit(animation.events[target]);
         return;
      case Channel::Deform:
         // Only lists that exist: a slot alone does not say which mesh a new list would push.
         for (auto& [deformed, keys] : animation.deforms)
         {
            if (deformed.slot == target)
            {
               visit(keys);
            }
         }
         return;
      case Channel::Sequence:
         for (auto& [sequenced, keys] : animation.sequences)
         {
            if (sequenced.slot == target)
            {
               visit(keys);
            }
         }
         return;
      case Channel::PhysicsInertia:
      case Channel::PhysicsStrength:
      case Channel::PhysicsDamping:
      case Channel::PhysicsMass:
      case Channel::PhysicsWind:
      case Channel::PhysicsGravity:
      case Channel::PhysicsMix:
      {
         const auto property = std::ranges::find(physicsChannels, channel) - physicsChannels.begin();
         visit(animation.physics[target].*(physicsProperties[static_cast<size_t>(property)].keys));
         return;
      }
      case Channel::PhysicsReset:
         visit(animation.physics[target].resets);
         return;
   }
}

// Puts `key` into the sorted `keys`, replacing a key on the same frame.
template <typename Value>
void placeKey(Keys<Value>& keys, const Key<Value>& key)
{
   removeKey(keys, key.frame);
   keys.insert(std::ranges::lower_bound(keys, key.frame, {}, &Key<Value>::frame), key);
}

// Takes the selected keys out of `keys`.
template <typename Value>
Keys<Value> takeSelected(Keys<Value>& keys, Channel channel, int target, const KeySelection& selection)
{
   const auto isSelected = [&](const Key<Value>& k) { return selection.contains({channel, target, k.frame}); };
   const auto selected = std::ranges::stable_partition(keys, [&](const Key<Value>& k) { return !isSelected(k); });
   Keys<Value> taken(selected.begin(), selected.end());
   keys.erase(selected.begin(), selected.end());
   return taken;
}

// Gives every selected key the frame `newFrame(frame)` (clamped to the animation), replacing
// the keys it lands on.
KeySelection retimeSelectedKeys(Animation& animation, const KeySelection& selection, const std::function<int(int)>& newFrame)
{
   KeySelection retimed;
   forEachChannel(
      animation,
      [&](Channel channel, int target, auto& keys)
      {
         for (auto key : takeSelected(keys, channel, target, selection))
         {
            key.frame = std::clamp(newFrame(key.frame), 0, animation.frameCount);
            placeKey(keys, key);
            retimed.insert({channel, target, key.frame});
         }
      }
   );
   dropEmptyTimelines(animation);
   return retimed;
}

// The key a looping list passes through at the loop seam: between its last key and its first
// key, which comes again one loop later. The seam splits that stretch, so it takes its easing.
template <typename Value>
Key<Value> seamKey(const Keys<Value>& keys, int loopEnd)
{
   const Key<Value>& last = keys.back();
   const Key<Value>& first = keys.front();
   const double span = static_cast<double>(first.frame + loopEnd - last.frame);
   Key<Value> seam = last;
   seam.frame = 0;
   seam.value = interpolateKeys(last, first, (loopEnd - last.frame) / span);
   return seam;
}

// Keys frame 0 at the loop end again, after a key at frame 0 where there is none yet.
template <typename Value>
void closeSeam(Keys<Value>& keys, int loopEnd)
{
   if (keys.front().frame != 0)
   {
      keys.insert(keys.begin(), seamKey(keys, loopEnd));
   }
   Key<Value> end = keys.front();
   end.frame = loopEnd;
   placeKey(keys, end);
}

// Moves the selected keys of one list by `offset` frames around the loop. In a closed loop the
// key at the loop end repeats the key at frame 0, so the two move as one.
template <typename Value>
KeySelection shiftChannelAroundLoop(Keys<Value>& keys, Channel channel, int target, const KeySelection& selection, int offset, int loopEnd)
{
   std::set<int> frames;
   for (const auto& k : keys)
   {
      if (selection.contains({channel, target, k.frame}))
      {
         frames.insert(k.frame);
      }
   }
   if (frames.empty())
   {
      return {};
   }
   const bool isClosed = (keys.size() > 1) && (keys.front().frame == 0) && (keys.back().frame == loopEnd);
   if (isClosed)
   {
      if (frames.erase(loopEnd) > 0)
      {
         frames.insert(0);
      }
      keys.pop_back();
   }
   const auto moving = std::ranges::stable_partition(keys, [&](const Key<Value>& k) { return !frames.contains(k.frame); });
   const Keys<Value> taken(moving.begin(), moving.end());
   keys.erase(moving.begin(), moving.end());

   KeySelection shifted;
   for (auto key : taken)
   {
      key.frame = wrapFrame(key.frame + offset, loopEnd);
      placeKey(keys, key);
      shifted.insert({channel, target, key.frame});
   }
   if (isClosed)
   {
      closeSeam(keys, loopEnd);
      if (shifted.contains({channel, target, 0}))
      {
         shifted.insert({channel, target, loopEnd});
      }
   }
   return shifted;
}

KeySelection shiftSelectedKeysAroundLoop(Animation& animation, const KeySelection& selection, int offset)
{
   KeySelection shifted;
   forEachChannel(
      animation,
      [&](Channel channel, int target, auto& keys)
      { shifted.merge(shiftChannelAroundLoop(keys, channel, target, selection, offset, animation.frameCount)); }
   );
   return shifted;
}

KeySelection moveSelectedKeysWithinLoop(Animation& animation, const KeySelection& selection, int frameOffset)
{
   const auto [first, last] = std::ranges::minmax(selection, {}, &KeyRef::frame);
   const int offset = std::clamp(frameOffset, -first.frame, animation.frameCount - last.frame);
   return retimeSelectedKeys(animation, selection, [offset](int frame) { return frame + offset; });
}
}  // namespace

Channel physicsChannel(size_t property)
{
   return physicsChannels[property];
}

bool isBoneChannel(Channel channel)
{
   return (channel == Channel::Rotate) || (channel == Channel::Translate) || (channel == Channel::Scale) || (channel == Channel::Shear);
}

std::vector<KeyRef> allKeys(const Animation& animation)
{
   std::vector<KeyRef> keys;
   forEachChannel(
      animation,
      [&](Channel channel, int target, const auto& list)
      {
         for (const auto& k : list)
         {
            keys.push_back({channel, target, k.frame});
         }
      }
   );
   return keys;
}

KeySelection keysOnFrame(const Animation& animation, int frame)
{
   KeySelection column;
   std::ranges::copy_if(allKeys(animation), std::inserter(column, column.end()), [frame](const KeyRef& k) { return k.frame == frame; });
   return column;
}

KeySelection existingKeys(const Animation& animation, const KeySelection& selection)
{
   KeySelection existing;
   for (const KeyRef& key : allKeys(animation))
   {
      if (selection.contains(key))
      {
         existing.insert(key);
      }
   }
   return existing;
}

KeySelection keysOfSelectedChannels(const Animation& animation, const KeySelection& selection)
{
   const auto channelOf = [](const KeyRef& k) { return std::pair{k.channel, k.target}; };
   std::set<std::pair<Channel, int>> channels;
   std::ranges::transform(selection, std::inserter(channels, channels.end()), channelOf);
   KeySelection rows;
   std::ranges::copy_if(
      allKeys(animation), std::inserter(rows, rows.end()), [&](const KeyRef& k) { return channels.contains(channelOf(k)); }
   );
   return rows;
}

KeySelection moveSelectedKeys(Animation& animation, const KeySelection& selection, int frameOffset)
{
   if (selection.empty())
   {
      return selection;
   }
   if (animation.loopMode == LoopMode::Loop)
   {
      return shiftSelectedKeysAroundLoop(animation, selection, frameOffset);
   }
   return moveSelectedKeysWithinLoop(animation, selection, frameOffset);
}

KeySelection scaleKeyTiming(Animation& animation, const KeySelection& selection, int pivotFrame, double factor)
{
   return retimeSelectedKeys(
      animation,
      selection,
      [pivotFrame, factor](int frame) { return pivotFrame + static_cast<int>(std::lround((frame - pivotFrame) * factor)); }
   );
}

void deleteKeys(Animation& animation, const KeySelection& selection)
{
   forEachChannel(animation, [&](Channel channel, int target, auto& keys) { takeSelected(keys, channel, target, selection); });
   dropEmptyTimelines(animation);
}

void setEasing(Animation& animation, const KeySelection& selection, const Curve& curve)
{
   forEachChannel(
      animation,
      [&](Channel channel, int target, auto& keys)
      {
         for (auto& k : keys)
         {
            if (selection.contains({channel, target, k.frame}))
            {
               k.curve = curve;
               k.curveY.reset();
            }
         }
      }
   );
}

std::optional<Curve> sharedEasing(const Animation& animation, const KeySelection& selection)
{
   std::optional<Curve> shared;
   bool isShared = true;
   forEachChannel(
      animation,
      [&](Channel channel, int target, const auto& keys)
      {
         for (const auto& k : keys)
         {
            if (!selection.contains({channel, target, k.frame}))
            {
               continue;
            }
            // A key whose y eases its own way has no single easing.
            const bool isSame = !k.curveY.has_value() || (*k.curveY == k.curve);
            isShared = isShared && isSame && (!shared.has_value() || (*shared == k.curve));
            shared = k.curve;
         }
      }
   );
   return isShared ? shared : std::nullopt;
}

namespace
{
// Puts `key` into the list of `channel`, replacing a key on its frame. A function of its own,
// not a lambda inside forEachChannel's generic lambda: MSVC crashes compiling that nesting.
template <typename KeyType>
void placeKeyIn(Animation& animation, Channel channel, int target, const KeyType& key)
{
   visitChannel(
      animation,
      channel,
      target,
      [&](auto& list)
      {
         if constexpr (std::is_same_v<typename std::decay_t<decltype(list)>::value_type, KeyType>)
         {
            placeKey(list, key);
         }
      }
   );
}
}  // namespace

KeyClipboard copyKeys(const Animation& animation, const KeySelection& selection)
{
   KeyClipboard clipboard;
   const KeySelection copied = existingKeys(animation, selection);
   if (copied.empty())
   {
      return clipboard;
   }
   const int first = std::ranges::min(copied, {}, &KeyRef::frame).frame;
   clipboard.keys.frameCount = animation.frameCount;
   forEachChannel(
      animation,
      [&](Channel channel, int target, const auto& keys)
      {
         for (auto key : keys)
         {
            if (copied.contains({channel, target, key.frame}))
            {
               key.frame -= first;
               placeKeyIn(clipboard.keys, channel, target, key);
            }
         }
      }
   );
   return clipboard;
}

KeySelection pasteKeys(Animation& animation, const KeyClipboard& clipboard, int frame, std::optional<int> ontoBone)
{
   const Animation& copied = clipboard.keys;
   const bool isFromOneBone = (copied.bones.size() == 1) && copied.attachments.empty() && copied.ik.empty() && copied.paths.empty() &&
                              copied.sliders.empty() && copied.transforms.empty() && copied.colors.empty() && copied.darkColors.empty() &&
                              copied.drawOrder.empty() && copied.events.empty() && copied.physics.empty();
   const bool isRetargeted = ontoBone.has_value() && isFromOneBone;
   KeySelection pasted;
   forEachChannel(
      clipboard.keys,
      [&](Channel channel, int target, const auto& keys)
      {
         const int destination = isRetargeted ? *ontoBone : target;
         for (auto key : keys)
         {
            key.frame += frame;
            if (key.frame > animation.frameCount)
            {
               continue;
            }
            placeKeyIn(animation, channel, destination, key);
            pasted.insert({channel, destination, key.frame});
         }
      }
   );
   dropEmptyTimelines(animation);
   return pasted;
}
