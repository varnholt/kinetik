#include "core/hitboxes.h"

#include <algorithm>

#include "core/slot_edits.h"

namespace
{
// A box along a bone without an image: its length, and this many sprite pixels to each side
// (or around its origin when it has no length).
constexpr double boxHalfWidthSpritePixels = 4.0;
constexpr const char* hitboxSuffix = "_hitbox";

// Corners of the image of `attachment` in its bone's space, counter-clockwise.
std::vector<Vec2> outlineOf(const RegionAttachment& attachment)
{
   const Affine toBone = Affine::fromTransform(attachment.position, attachment.rotation, attachment.scale);
   const double w = attachment.width / 2.0;
   const double h = attachment.height / 2.0;
   return {toBone.apply({-w, -h}), toBone.apply({w, -h}), toBone.apply({w, h}), toBone.apply({-w, h})};
}

std::vector<Vec2> defaultCorners(const Project& project, int bone)
{
   const Rig& rig = project.spine.rig;
   for (const SlotData& slot : rig.slots)
   {
      if ((slot.bone == bone) && slot.setupAttachment)
      {
         if (const RegionAttachment* image = rig.findAttachment(static_cast<int>(&slot - rig.slots.data()), *slot.setupAttachment))
         {
            return outlineOf(*image);
         }
      }
   }
   const double half = boxHalfWidthSpritePixels * project.settings.pixel.scale;
   const double length = rig.bones[bone].length;
   const double start = (length > 0) ? 0.0 : -half;
   const double end = (length > 0) ? length : half;
   return {{start, -half}, {end, -half}, {end, half}, {start, half}};
}

std::string unusedSlotName(const Rig& rig, const std::string& base)
{
   std::string name = base;
   for (int n = 2; rig.findSlot(name) >= 0; ++n)
   {
      name = base + "_" + std::to_string(n);
   }
   return name;
}
}  // namespace

std::vector<PlacedHitbox> visibleHitboxes(const Rig& rig, const Pose& pose, const WorldPose& world)
{
   std::vector<PlacedHitbox> hitboxes;
   for (int slot : completeDrawOrder(pose.drawOrder, static_cast<int>(rig.slots.size())))
   {
      const AttachmentName& shown = (slot < static_cast<int>(pose.attachments.size())) ? pose.attachments[slot] : AttachmentName();
      const BoundingBoxAttachment* box = shown ? rig.findBoundingBox(slot, *shown) : nullptr;
      if (box == nullptr)
      {
         continue;
      }
      PlacedHitbox placed{slot, box->name, {}};
      const Affine& bone = world.bones[rig.slots[slot].bone];
      for (const Vec2& corner : box->vertices)
      {
         placed.points.push_back(bone.apply(corner));
      }
      hitboxes.push_back(std::move(placed));
   }
   return hitboxes;
}

int addHitbox(Project& project, int bone)
{
   const Rig& rig = project.spine.rig;
   SlotData slot;
   slot.name = unusedSlotName(rig, rig.bones[bone].name + hitboxSuffix);
   slot.bone = bone;
   slot.boundingBoxes.push_back({slot.name, defaultCorners(project, bone)});
   slot.setupAttachment = slot.name;
   return addSlot(project, slot);
}

void removeHitbox(Project& project, int slot, const std::string& name)
{
   SlotData& data = project.spine.rig.slots[slot];
   std::erase_if(data.boundingBoxes, [&name](const BoundingBoxAttachment& box) { return box.name == name; });
   if (data.setupAttachment == name)
   {
      data.setupAttachment.reset();
   }
   if (data.boundingBoxes.empty() && data.attachments.empty())
   {
      removeSlot(project, slot);
   }
}
