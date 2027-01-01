#include "core/masks.h"

#include <algorithm>

#include "core/clipping.h"
#include "core/hitboxes.h"
#include "core/rig_building.h"
#include "core/slot_edits.h"

namespace
{
constexpr const char* maskSuffix = "_mask";

ClippingAttachment* findMask(Project& project, int slot, const std::string& name)
{
   auto& masks = project.spine.rig.slots[slot].clippings;
   const auto mask = std::ranges::find(masks, name, &ClippingAttachment::name);
   return (mask == masks.end()) ? nullptr : &*mask;
}

// The picture slots `isOn` accepts the bone of, as the range from the back to the front one.
template <typename IsOn>
MaskedParts pictureRange(const Rig& rig, IsOn&& isOn)
{
   MaskedParts range;
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      if (isPictureSlot(rig, slot) && isOn(rig.slots[slot].bone))
      {
         range.first = (range.first < 0) ? slot : range.first;
         range.last = slot;
      }
   }
   return range;
}

// What a new mask on `bone` cuts: its own pictures, those below it, or the frontmost one.
MaskedParts defaultParts(const Rig& rig, int bone)
{
   MaskedParts parts = pictureRange(rig, [bone](int other) { return other == bone; });
   if (parts.first < 0)
   {
      parts = pictureRange(rig, [&rig, bone](int other) { return rig.isDescendant(other, bone); });
   }
   if (parts.first < 0)
   {
      parts = pictureRange(rig, [](int) { return true; });
      parts.first = parts.last;
   }
   return parts;
}

void renameShown(AttachmentName& shown, const std::string& from, const std::string& to)
{
   if (shown == from)
   {
      shown = to;
   }
}
}  // namespace

std::vector<PlacedOutline> visibleMasks(const Rig& rig, const Pose& pose, const WorldPose& world)
{
   std::vector<PlacedOutline> masks;
   for (int slot : completeDrawOrder(pose.drawOrder, static_cast<int>(rig.slots.size())))
   {
      const AttachmentName& shown = (slot < static_cast<int>(pose.attachments.size())) ? pose.attachments[slot] : AttachmentName();
      if (const ClippingAttachment* mask = shown ? rig.findClipping(slot, *shown) : nullptr)
      {
         masks.push_back({slot, mask->name, clippingOutline(*mask, world)});
      }
   }
   return masks;
}

bool isPictureSlot(const Rig& rig, int slot)
{
   const auto hasPicture = [slot](const Skin& skin)
   { return std::ranges::any_of(skin.attachments, [slot](const SkinAttachment& entry) { return entry.slot == slot; }); };
   return !rig.slots[slot].attachments.empty() || std::ranges::any_of(rig.skins, hasPicture);
}

int addMask(Project& project, int bone)
{
   const Rig& rig = project.spine.rig;
   SlotData slot;
   slot.name = uniqueName(rig.bones[bone].name + maskSuffix, [&rig](const std::string& name) { return rig.findSlot(name) >= 0; });
   slot.bone = bone;
   slot.setupAttachment = slot.name;
   ClippingAttachment mask;
   mask.name = slot.name;
   for (const Vec2& corner : defaultOutline(project, bone))
   {
      mask.points.push_back({{bone, corner, 1.0}});
   }
   slot.clippings.push_back(mask);
   const MaskedParts parts = defaultParts(rig, bone);
   const int added = addSlot(project, slot);
   return (parts.first < 0) ? added : setMaskedParts(project, added, slot.name, parts.first, parts.last);
}

void removeMask(Project& project, int slot, const std::string& name)
{
   SlotData& data = project.spine.rig.slots[slot];
   std::erase_if(data.clippings, [&name](const ClippingAttachment& mask) { return mask.name == name; });
   if (data.setupAttachment == name)
   {
      data.setupAttachment.reset();
   }
   if (project.spine.rig.attachmentNames(slot).empty() && data.boundingBoxes.empty())
   {
      removeSlot(project, slot);
      return;
   }
   for (Animation& animation : project.spine.animations)
   {
      if (const auto keys = animation.attachments.find(slot); keys != animation.attachments.end())
      {
         for (auto& key : keys->second)
         {
            key.value = (key.value == name) ? AttachmentName() : key.value;
         }
      }
   }
}

bool renameMask(Project& project, int slot, const std::string& name, const std::string& newName)
{
   Rig& rig = project.spine.rig;
   ClippingAttachment* mask = findMask(project, slot, name);
   const std::vector<std::string> taken = rig.attachmentNames(slot);
   const bool isOwnSlot = rig.slots[slot].name == name;
   const bool isTaken = (std::ranges::find(taken, newName) != taken.end()) || (rig.findBoundingBox(slot, newName) != nullptr) ||
                        (isOwnSlot && (rig.findSlot(newName) >= 0));
   if ((mask == nullptr) || newName.empty() || isTaken)
   {
      return false;
   }
   mask->name = newName;
   if (isOwnSlot)
   {
      rig.slots[slot].name = newName;
   }
   renameShown(rig.slots[slot].setupAttachment, name, newName);
   for (Animation& animation : project.spine.animations)
   {
      if (const auto keys = animation.attachments.find(slot); keys != animation.attachments.end())
      {
         for (auto& key : keys->second)
         {
            renameShown(key.value, name, newName);
         }
      }
   }
   for (SavedPose& saved : project.poses)
   {
      if (slot < static_cast<int>(saved.pose.attachments.size()))
      {
         renameShown(saved.pose.attachments[slot], name, newName);
      }
   }
   return true;
}

MaskedParts partsCutBy(const Rig& rig, int slot, const ClippingAttachment& mask)
{
   MaskedParts parts;
   const int slotCount = static_cast<int>(rig.slots.size());
   // An end slot behind the mask never comes: everything in front of it is cut.
   const int end = (mask.endSlot > slot) ? mask.endSlot : (slotCount - 1);
   for (int other = slot + 1; other <= end; ++other)
   {
      if (isPictureSlot(rig, other))
      {
         parts.first = (parts.first < 0) ? other : parts.first;
         parts.last = other;
      }
   }
   return parts;
}

int setMaskedParts(Project& project, int slot, const std::string& name, int first, int last)
{
   Rig& rig = project.spine.rig;
   ClippingAttachment* mask = findMask(project, slot, name);
   if (mask == nullptr)
   {
      return slot;
   }
   mask->endSlot = std::max(first, last);
   DrawOrder order;
   for (int other = 0; other < static_cast<int>(rig.slots.size()); ++other)
   {
      if (other == std::min(first, last))
      {
         order.push_back(slot);
      }
      if (other != slot)
      {
         order.push_back(other);
      }
   }
   const auto place = std::ranges::find(order, slot);
   if (place == order.end())
   {
      return slot;
   }
   const int moved = static_cast<int>(place - order.begin());
   if (moved != slot)
   {
      reorderSlots(project, order);
   }
   return moved;
}

void moveMaskCorner(ClippingAttachment& mask, const WorldPose& world, int corner, Vec2 target)
{
   const Vec2 move = target - clippingOutline(mask, world)[corner];
   for (BoneInfluence& influence : mask.points[corner])
   {
      const Affine& bone = world.bones[influence.bone];
      influence.position = bone.inverse().apply(bone.apply(influence.position) + move);
   }
}

void insertMaskCorner(ClippingAttachment& mask, const WorldPose& world, int cornerBefore, Vec2 at)
{
   const std::vector<BoneInfluence> before = mask.points[cornerBefore];
   mask.points.insert(mask.points.begin() + cornerBefore + 1, before);
   moveMaskCorner(mask, world, cornerBefore + 1, at);
}
