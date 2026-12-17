#include "core/rig.h"

#include <algorithm>

int Rig::findBone(const std::string& name) const
{
   const auto it = std::ranges::find(bones, name, &BoneData::name);
   return (it == bones.end()) ? -1 : static_cast<int>(it - bones.begin());
}

int Rig::findSlot(const std::string& name) const
{
   const auto it = std::ranges::find(slots, name, &SlotData::name);
   return (it == slots.end()) ? -1 : static_cast<int>(it - slots.begin());
}

int Rig::findIkConstraint(const std::string& name) const
{
   const auto it = std::ranges::find(ikConstraints, name, &IkConstraintData::name);
   return (it == ikConstraints.end()) ? -1 : static_cast<int>(it - ikConstraints.begin());
}

int Rig::findEvent(const std::string& name) const
{
   const auto it = std::ranges::find(events, name, &EventData::name);
   return (it == events.end()) ? -1 : static_cast<int>(it - events.begin());
}

const BoundingBoxAttachment* Rig::findBoundingBox(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& boxes = slots[slot].boundingBoxes;
   const auto it = std::ranges::find(boxes, name, &BoundingBoxAttachment::name);
   return (it == boxes.end()) ? nullptr : &*it;
}

const RegionAttachment* Rig::findAttachment(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& attachments = slots[slot].attachments;
   const auto it = std::ranges::find(attachments, name, &RegionAttachment::name);
   return (it == attachments.end()) ? nullptr : &*it;
}

bool Rig::isDescendant(int bone, int ancestor) const
{
   for (int b = bone; b >= 0; b = bones[b].parent)
   {
      if (b == ancestor)
      {
         return true;
      }
   }
   return false;
}

bool Rig::isIkTarget(int bone) const
{
   return std::ranges::any_of(ikConstraints, [bone](const IkConstraintData& ik) { return ik.target == bone; });
}

int Rig::ikConstraintContaining(int bone) const
{
   for (size_t i = 0; i < ikConstraints.size(); ++i)
   {
      if (std::ranges::find(ikConstraints[i].bones, bone) != ikConstraints[i].bones.end())
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int Rig::ikConstraintFor(int bone) const
{
   const auto targeting = std::ranges::find(ikConstraints, bone, &IkConstraintData::target);
   if (targeting != ikConstraints.end())
   {
      return static_cast<int>(targeting - ikConstraints.begin());
   }
   return ikConstraintContaining(bone);
}
