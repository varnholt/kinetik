#include "core/key_edits.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <type_traits>

#include "core/cycle_tools.h"

namespace
{
// Calls `visit(channel, target, keys)` on every key list of `animation`.
template <typename AnimationType, typename Visit>
void forEachChannel(AnimationType& animation, Visit&& visit)
{
   for (auto& [bone, timelines] : animation.bones)
   {
      visit(Channel::Rotate, bone, timelines.rotate);
      visit(Channel::Translate, bone, timelines.translate);
      visit(Channel::Scale, bone, timelines.scale);
   }
   for (auto& [slot, keys] : animation.attachments)
   {
      visit(Channel::Attachment, slot, keys);
   }
   for (auto& [constraint, keys] : animation.ik)
   {
      visit(Channel::Ik, constraint, keys);
   }
   for (auto& [slot, keys] : animation.colors)
   {
      visit(Channel::Color, slot, keys);
   }
   if (!animation.drawOrder.empty())
   {
      visit(Channel::DrawOrder, 0, animation.drawOrder);
   }
   for (auto& [event, keys] : animation.events)
   {
      visit(Channel::Event, event, keys);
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
      case Channel::Attachment:
         visit(animation.attachments[target]);
         return;
      case Channel::Ik:
         visit(animation.ik[target]);
         return;
      case Channel::Color:
         visit(animation.colors[target]);
         return;
      case Channel::DrawOrder:
         visit(animation.drawOrder);
         return;
      case Channel::Event:
         visit(animation.events[target]);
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
}  // namespace

bool isBoneChannel(Channel channel)
{
   return (channel == Channel::Rotate) || (channel == Channel::Translate) || (channel == Channel::Scale);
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

KeySelection moveSelectedKeys(Animation& animation, const KeySelection& selection, int frameOffset)
{
   if (selection.empty())
   {
      return selection;
   }
   const auto [first, last] = std::ranges::minmax(selection, {}, &KeyRef::frame);
   const int offset = std::clamp(frameOffset, -first.frame, animation.frameCount - last.frame);
   return retimeSelectedKeys(animation, selection, [offset](int frame) { return frame + offset; });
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
            }
         }
      }
   );
}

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
               visitChannel(
                  clipboard.keys,
                  channel,
                  target,
                  [&](auto& list)
                  {
                     if constexpr (std::is_same_v<std::decay_t<decltype(list)>, std::decay_t<decltype(keys)>>)
                     {
                        list.push_back(key);
                     }
                  }
               );
            }
         }
      }
   );
   return clipboard;
}

KeySelection pasteKeys(Animation& animation, const KeyClipboard& clipboard, int frame, std::optional<int> ontoBone)
{
   const Animation& copied = clipboard.keys;
   const bool isFromOneBone = (copied.bones.size() == 1) && copied.attachments.empty() && copied.ik.empty() && copied.colors.empty() &&
                              copied.drawOrder.empty() && copied.events.empty();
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
            visitChannel(
               animation,
               channel,
               destination,
               [&](auto& list)
               {
                  if constexpr (std::is_same_v<std::decay_t<decltype(list)>, std::decay_t<decltype(keys)>>)
                  {
                     placeKey(list, key);
                  }
               }
            );
            pasted.insert({channel, destination, key.frame});
         }
      }
   );
   dropEmptyTimelines(animation);
   return pasted;
}
