#include "core/slot_edits.h"

#include <algorithm>

#include "core/path_edits.h"

namespace
{
constexpr int removedSlot = -1;

// newIndex[old slot] is the slot's index afterwards, or `removedSlot`.
using SlotRemap = std::vector<int>;

template <typename Value>
std::map<int, Value> remapped(const std::map<int, Value>& bySlot, const SlotRemap& newIndex)
{
   std::map<int, Value> result;
   for (const auto& [slot, value] : bySlot)
   {
      if ((slot < static_cast<int>(newIndex.size())) && (newIndex[slot] != removedSlot))
      {
         result[newIndex[slot]] = value;
      }
   }
   return result;
}

DrawOrder remapped(const DrawOrder& order, const SlotRemap& newIndex)
{
   DrawOrder result;
   for (int slot : order)
   {
      if ((slot >= 0) && (slot < static_cast<int>(newIndex.size())) && (newIndex[slot] != removedSlot))
      {
         result.push_back(newIndex[slot]);
      }
   }
   return result;
}

// Deform and sequence keys follow their mesh, path or picture to its new slot; those of a removed slot go.
template <typename Value>
std::map<DeformTarget, Value> remapped(const std::map<DeformTarget, Value>& byTarget, const SlotRemap& newIndex)
{
   std::map<DeformTarget, Value> result;
   for (const auto& [target, value] : byTarget)
   {
      if ((target.slot < static_cast<int>(newIndex.size())) && (newIndex[target.slot] != removedSlot))
      {
         DeformTarget moved = target;
         moved.slot = newIndex[target.slot];
         result[moved] = value;
      }
   }
   return result;
}

template <typename Value>
std::vector<Value> remapped(const std::vector<Value>& bySlot, const SlotRemap& newIndex, size_t slotCount)
{
   std::vector<Value> result(slotCount);
   for (size_t slot = 0; (slot < bySlot.size()) && (slot < newIndex.size()); ++slot)
   {
      if (newIndex[slot] != removedSlot)
      {
         result[newIndex[slot]] = bySlot[slot];
      }
   }
   return result;
}

// Renumbers the slots of every skin, path constraint, animation and saved pose; `project.spine.rig` already holds
// the slots in their new order. Skin parts of a removed slot go with it.
void applySlotRemap(Project& project, const SlotRemap& newIndex)
{
   const size_t slotCount = project.spine.rig.slots.size();
   for (Skin& skin : project.spine.rig.skins)
   {
      std::erase_if(skin.attachments, [&newIndex](const SkinAttachment& entry) { return newIndex[entry.slot] == removedSlot; });
      for (SkinAttachment& entry : skin.attachments)
      {
         entry.slot = newIndex[entry.slot];
      }
      std::erase_if(skin.paths, [&newIndex](const SkinPath& entry) { return newIndex[entry.slot] == removedSlot; });
      for (SkinPath& entry : skin.paths)
      {
         entry.slot = newIndex[entry.slot];
      }
   }
   renumberPathSlots(project, newIndex);
   for (SlotData& slot : project.spine.rig.slots)
   {
      for (ClippingAttachment& clipping : slot.clippings)
      {
         clipping.endSlot = (clipping.endSlot < 0) ? -1 : std::max(-1, newIndex[clipping.endSlot]);
      }
   }
   for (Animation& animation : project.spine.animations)
   {
      animation.attachments = remapped(animation.attachments, newIndex);
      animation.colors = remapped(animation.colors, newIndex);
      animation.deforms = remapped(animation.deforms, newIndex);
      animation.sequences = remapped(animation.sequences, newIndex);
      animation.darkColors = remapped(animation.darkColors, newIndex);
      for (auto& key : animation.drawOrder)
      {
         key.value = remapped(key.value, newIndex);
      }
   }
   for (SavedPose& saved : project.poses)
   {
      saved.pose.attachments = remapped(saved.pose.attachments, newIndex, slotCount);
      saved.pose.colors = remapped(saved.pose.colors, newIndex, slotCount);
      saved.pose.deforms = remapped(saved.pose.deforms, newIndex);
      saved.pose.sequenceIndices = remapped(saved.pose.sequenceIndices, newIndex);
      saved.pose.darkColors.clear();  // drawn with the slots' own tint black
      saved.pose.drawOrder = completeDrawOrder(remapped(saved.pose.drawOrder, newIndex), static_cast<int>(slotCount));
   }
}

// Before `removed` goes: a mask that ended there ends at the part before it. One that cut nothing
// else is hidden, or it would cut every part in front of it.
void keepMasksWithoutTheirEnd(Rig& rig, int removed)
{
   for (int slot = 0; slot < removed; ++slot)
   {
      for (ClippingAttachment& clipping : rig.slots[slot].clippings)
      {
         if (clipping.endSlot != removed)
         {
            continue;
         }
         const int before = removed - 1;
         clipping.endSlot = (before > slot) ? before : -1;
         if ((clipping.endSlot < 0) && (rig.slots[slot].setupAttachment == clipping.name))
         {
            rig.slots[slot].setupAttachment.reset();
         }
      }
   }
}
}  // namespace

int addSlot(Project& project, const SlotData& slot)
{
   std::vector<SlotData>& slots = project.spine.rig.slots;
   slots.push_back(slot);
   const int added = static_cast<int>(slots.size()) - 1;
   for (SavedPose& saved : project.poses)
   {
      saved.pose.attachments.resize(added);
      saved.pose.colors.resize(added);
      saved.pose.attachments.push_back(slot.setupAttachment);
      saved.pose.colors.push_back(slot.color);
      saved.pose.drawOrder = completeDrawOrder(saved.pose.drawOrder, added + 1);
   }
   return added;
}

void insertSlot(Project& project, int index, const SlotData& slot)
{
   const int added = addSlot(project, slot);
   DrawOrder order = setupDrawOrder(added);
   order.insert(order.begin() + std::clamp(index, 0, added), added);
   reorderSlots(project, order);
}

void removeSlot(Project& project, int slot)
{
   std::vector<SlotData>& slots = project.spine.rig.slots;
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return;
   }
   keepMasksWithoutTheirEnd(project.spine.rig, slot);
   SlotRemap newIndex(slots.size());
   for (int s = 0; s < static_cast<int>(slots.size()); ++s)
   {
      newIndex[s] = (s < slot) ? s : ((s == slot) ? removedSlot : s - 1);
   }
   slots.erase(slots.begin() + slot);
   applySlotRemap(project, newIndex);
}

void reorderSlots(Project& project, const DrawOrder& order)
{
   std::vector<SlotData>& slots = project.spine.rig.slots;
   const DrawOrder complete = completeDrawOrder(order, static_cast<int>(slots.size()));
   SlotRemap newIndex(slots.size());
   std::vector<SlotData> reordered;
   for (int oldSlot : complete)
   {
      newIndex[oldSlot] = static_cast<int>(reordered.size());
      reordered.push_back(slots[oldSlot]);
   }
   slots = std::move(reordered);
   applySlotRemap(project, newIndex);
}

std::vector<int> slotsToKeyAttachments(const Rig& rig, int selectedBone)
{
   std::vector<int> slots;
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      if (!rig.slots[slot].clippings.empty() && rig.slots[slot].attachments.empty())
      {
         continue;  // masks are switched on and off in their own section
      }
      const size_t count = rig.attachmentNames(slot).size();
      if ((count > 1) || ((count == 1) && (rig.slots[slot].bone == selectedBone)))
      {
         slots.push_back(slot);
      }
   }
   return slots;
}

std::vector<int> slotsOfBone(const Rig& rig, int bone)
{
   std::vector<int> result;
   for (size_t s = 0; s < rig.slots.size(); ++s)
   {
      if (rig.slots[s].bone == bone)
      {
         result.push_back(static_cast<int>(s));
      }
   }
   return result;
}
