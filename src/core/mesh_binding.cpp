#include "core/mesh_binding.h"

#include <algorithm>

namespace
{
bool isBone(const WorldPose& world, int bone)
{
   return (bone >= 0) && (bone < static_cast<int>(world.bones.size()));
}

// The index of the first influence of `point` in a deform key.
int firstInfluence(const Mesh& mesh, int point)
{
   int index = 0;
   for (int p = 0; p < point; ++p)
   {
      index += static_cast<int>(mesh.influences[p].size());
   }
   return index;
}

// Two influences on one bone become one, so a point lists each bone once.
void mergeSameBones(std::vector<BoneInfluence>& influences)
{
   std::vector<BoneInfluence> merged;
   for (const BoneInfluence& influence : influences)
   {
      const auto same = std::ranges::find(merged, influence.bone, &BoneInfluence::bone);
      if (same == merged.end())
      {
         merged.push_back(influence);
      }
      else
      {
         same->weight += influence.weight;
      }
   }
   influences = std::move(merged);
}
}  // namespace

int linkedSlot(const Rig& rig, int slot, const MeshLink& link)
{
   return link.slot.empty() ? slot : rig.findSlot(link.slot);
}

const RegionAttachment* linkedParent(const Rig& rig, int slot, const MeshLink& link)
{
   const std::optional<int> skin = rig.findSkin(link.skin);
   const int parentSlot = linkedSlot(rig, slot, link);
   if (!skin || (parentSlot < 0))
   {
      return nullptr;
   }
   const RegionAttachment* parent =
      (*skin == defaultSkin) ? rig.findAttachment(parentSlot, link.parent) : rig.skins[*skin].find(parentSlot, link.parent);
   return ((parent != nullptr) && parent->mesh && !parent->link) ? parent : nullptr;
}

WorldPose setupWorld(const Rig& rig)
{
   return solveWorld(rig, setupPose(rig));
}

std::vector<Vec2> meshWorldPoints(const Mesh& mesh, const WorldPose& world, const VertexOffsets& offsets)
{
   const bool hasOffsets = static_cast<int>(offsets.size()) == mesh.influenceCount();
   std::vector<Vec2> points;
   points.reserve(mesh.influences.size());
   size_t index = 0;
   for (const auto& influences : mesh.influences)
   {
      Vec2 sum;
      for (const BoneInfluence& influence : influences)
      {
         const Vec2 local = hasOffsets ? (influence.position + offsets[index]) : influence.position;
         ++index;
         if (isBone(world, influence.bone))
         {
            sum = sum + (world.bones[influence.bone].apply(local) * influence.weight);
         }
      }
      points.push_back(sum);
   }
   return points;
}

void pushPointTo(const Mesh& mesh, const WorldPose& world, int point, Vec2 from, Vec2 target, VertexOffsets& offsets)
{
   offsets.resize(mesh.influenceCount());
   const Vec2 push = target - from;
   int index = firstInfluence(mesh, point);
   // Each bone moves its share by the same amount, so the weighted sum moves by `push` exactly.
   for (const BoneInfluence& influence : mesh.influences[point])
   {
      if (isBone(world, influence.bone))
      {
         offsets[index] = offsets[index] + world.bones[influence.bone].inverse().applyToDirection(push);
      }
      ++index;
   }
}

DeformTarget deformTargetOf(const Rig& rig, int slot, const std::string& name, int skin)
{
   const bool isOtherSkin = (skin >= 0) && (skin < static_cast<int>(rig.skins.size()));
   const RegionAttachment* own = isOtherSkin ? rig.skins[skin].find(slot, name) : nullptr;
   const RegionAttachment* attachment = (own != nullptr) ? own : rig.findAttachment(slot, name);
   if ((attachment != nullptr) && attachment->link && attachment->link->usesParentDeforms)
   {
      return {attachment->link->skin, linkedSlot(rig, slot, *attachment->link), attachment->link->parent};
   }
   return {(own != nullptr) ? rig.skins[skin].name : std::string(defaultSkinName), slot, name};
}

VertexOffsets poseDeformOf(const Rig& rig, const Pose& pose, int slot, int skin, const RegionAttachment& attachment)
{
   const auto it = pose.deforms.find(deformTargetOf(rig, slot, attachment.name, skin));
   const bool fits =
      (it != pose.deforms.end()) && attachment.mesh && (static_cast<int>(it->second.size()) == attachment.mesh->influenceCount());
   return fits ? it->second : VertexOffsets{};
}

std::string poseImageOf(const Rig& rig, const Pose& pose, int slot, int skin, const RegionAttachment& attachment)
{
   if (!attachment.sequence)
   {
      return attachment.imageName();
   }
   const auto it = pose.sequenceIndices.find(deformTargetOf(rig, slot, attachment.name, skin));
   return (it != pose.sequenceIndices.end()) ? attachment.imageNameAt(it->second) : attachment.imageName();
}

void renumberMeshBones(Rig& rig, const std::vector<int>& newIndex)
{
   const WorldPose world = setupWorld(rig);
   auto keptAncestor = [&](int bone)
   {
      while ((bone >= 0) && (newIndex[bone] < 0))
      {
         bone = rig.bones[bone].parent;
      }
      return bone;
   };
   auto renumber = [&](std::vector<std::vector<BoneInfluence>>& points)
   {
      for (auto& influences : points)
      {
         for (BoneInfluence& influence : influences)
         {
            const int kept = keptAncestor(influence.bone);
            if ((kept >= 0) && (kept != influence.bone))
            {
               const Vec2 point = world.bones[influence.bone].apply(influence.position);
               influence.position = world.bones[kept].inverse().apply(point);
            }
            influence.bone = kept;
         }
         std::erase_if(influences, [](const BoneInfluence& influence) { return influence.bone < 0; });
         mergeSameBones(influences);
         normalizeWeights(influences);
         for (BoneInfluence& influence : influences)
         {
            influence.bone = newIndex[influence.bone];
         }
      }
   };
   forEachMesh(rig, [&](int, RegionAttachment& attachment) { renumber(attachment.mesh->influences); });
   for (SlotData& slot : rig.slots)
   {
      for (ClippingAttachment& clipping : slot.clippings)
      {
         renumber(clipping.points);
      }
   }
}

void keepMeshPointsInPlace(Rig& rig, int bone, const Affine& keepInPlace)
{
   auto keep = [&](std::vector<std::vector<BoneInfluence>>& points)
   {
      for (auto& influences : points)
      {
         for (BoneInfluence& influence : influences)
         {
            if (influence.bone == bone)
            {
               influence.position = keepInPlace.apply(influence.position);
            }
         }
      }
   };
   forEachMesh(rig, [&](int, RegionAttachment& attachment) { keep(attachment.mesh->influences); });
   for (SlotData& slot : rig.slots)
   {
      for (ClippingAttachment& clipping : slot.clippings)
      {
         keep(clipping.points);
      }
   }
}

bool unlinkMeshesOfOtherSlots(Rig& rig)
{
   bool isAnyUnlinked = false;
   const auto unlink = [&](RegionAttachment& attachment)
   {
      if (attachment.link && !attachment.link->slot.empty())
      {
         attachment.link.reset();
         isAnyUnlinked = true;
      }
   };
   for (SlotData& slot : rig.slots)
   {
      std::ranges::for_each(slot.attachments, unlink);
   }
   for (Skin& skin : rig.skins)
   {
      std::ranges::for_each(skin.attachments, unlink, &SkinAttachment::attachment);
   }
   return isAnyUnlinked;
}

void syncLinkedMeshes(Rig& rig)
{
   auto sync = [&rig](int slot, RegionAttachment& attachment)
   {
      if (!attachment.link)
      {
         return;
      }
      const RegionAttachment* parent = linkedParent(rig, slot, *attachment.link);
      if ((parent != nullptr) && (parent != &attachment))
      {
         attachment.mesh = parent->mesh;
      }
   };
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      for (RegionAttachment& attachment : rig.slots[slot].attachments)
      {
         sync(slot, attachment);
      }
   }
   for (Skin& skin : rig.skins)
   {
      for (SkinAttachment& entry : skin.attachments)
      {
         sync(entry.slot, entry.attachment);
      }
   }
}

bool isMeshImage(const Rig& rig, const std::string& imageName)
{
   auto shows = [&](const RegionAttachment& attachment) { return attachment.mesh && (attachment.imageName() == imageName); };
   for (const SlotData& slot : rig.slots)
   {
      if (std::ranges::any_of(slot.attachments, shows))
      {
         return true;
      }
   }
   for (const Skin& skin : rig.skins)
   {
      if (std::ranges::any_of(skin.attachments, [&](const SkinAttachment& entry) { return shows(entry.attachment); }))
      {
         return true;
      }
   }
   return false;
}
