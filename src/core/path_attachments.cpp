#include "core/path_attachments.h"

const PathAttachment* shownPath(const Rig& rig, const Pose& pose, int slot, int skin)
{
   if ((slot < 0) || (slot >= static_cast<int>(pose.attachments.size())) || !pose.attachments[slot])
   {
      return nullptr;
   }
   return rig.resolvePath(slot, *pose.attachments[slot], skin);
}

DeformTarget pathDeformTargetOf(const Rig& rig, int slot, const std::string& name, int skin)
{
   const bool isOwn = (skin >= 0) && (skin < static_cast<int>(rig.skins.size())) && (rig.skins[skin].findPath(slot, name) != nullptr);
   return {isOwn ? rig.skins[skin].name : std::string(defaultSkinName), slot, name};
}

const PathAttachment* deformedPath(const Rig& rig, const DeformTarget& target)
{
   const std::optional<int> skin = rig.findSkin(target.skin);
   if (!skin)
   {
      return nullptr;
   }
   return (*skin == defaultSkin) ? rig.findPath(target.slot, target.attachment) : rig.skins[*skin].findPath(target.slot, target.attachment);
}

VertexOffsets posePathDeformOf(const Rig& rig, const Pose& pose, int slot, int skin, const PathAttachment& path)
{
   const auto it = pose.deforms.find(pathDeformTargetOf(rig, slot, path.name, skin));
   const bool fits = (it != pose.deforms.end()) && (static_cast<int>(it->second.size()) == path.influenceCount());
   return fits ? it->second : VertexOffsets{};
}

std::vector<Vec2>
shownPathVertices(const Rig& rig, const Pose& pose, const WorldPose& world, int slot, int skin, const PathAttachment& path)
{
   return pathWorldVertices(path, world.bones, rig.slots[slot].bone, posePathDeformOf(rig, pose, slot, skin, path));
}
