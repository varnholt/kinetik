#pragma once

#include <string>
#include <vector>

#include "core/mesh.h"
#include "core/pose.h"
#include "core/rig.h"

// Where mesh points are on a pose, and keeping them in step when the rig's bones change.

// World transforms of the setup pose (IK included): what mesh points are bound to.
WorldPose setupWorld(const Rig& rig);

// The points of `mesh` in rig space on `world`: each point is the weighted sum of where its bones
// carry it, every influence pushed by its offset first, as Spine's runtimes compute it. Offsets
// that do not fit the mesh (it changed since they were keyed) are left out.
std::vector<Vec2> meshWorldPoints(const Mesh& mesh, const WorldPose& world, const VertexOffsets& offsets = {});

// The offsets that move the influences of `point` so it lands on `target` instead of `from`, its
// place on `world`, added to `offsets` (made full length first). The point's bones keep their
// share: a point between two bones still follows both.
void pushPointTo(const Mesh& mesh, const WorldPose& world, int point, Vec2 from, Vec2 target, VertexOffsets& offsets);

// The deform timeline that pushes the attachment `name` that `slot` shows in `skin`: its own, or
// the shared mesh's when it is linked and plays that mesh's keys.
DeformTarget deformTargetOf(const Rig& rig, int slot, const std::string& name, int skin);

// The offsets `pose` pushes `slot`'s mesh `attachment` with, as `skin` shows it; empty if none.
VertexOffsets poseDeformOf(const Rig& rig, const Pose& pose, int slot, int skin, const RegionAttachment& attachment);

// The image `pose` shows for `slot`'s `attachment`, as `skin` shows it: for a sequence the image
// its keys reached, else its setup image.
std::string poseImageOf(const Rig& rig, const Pose& pose, int slot, int skin, const RegionAttachment& attachment);

// Calls `visit(slot, attachment)` for every attachment with a mesh, in every skin.
template <typename Visit>
void forEachMesh(Rig& rig, Visit&& visit)
{
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      for (RegionAttachment& attachment : rig.slots[slot].attachments)
      {
         if (attachment.mesh)
         {
            visit(slot, attachment);
         }
      }
   }
   for (Skin& skin : rig.skins)
   {
      for (SkinAttachment& entry : skin.attachments)
      {
         if (entry.attachment.mesh)
         {
            visit(entry.slot, entry.attachment);
         }
      }
   }
}

// Before the bones are reordered or some removed (`newIndex[old]` is the new index, -1 for a
// removed bone): points that follow a removed bone follow its nearest kept ancestor instead,
// staying in place, then every influence takes its bone's new index.
void renumberMeshBones(Rig& rig, const std::vector<int>& newIndex);

// The setup transform of `bone` changes so that a point on it at p will be at `keepInPlace` * p
// in the bone's new space; points of meshes and masks on it stay where they are.
void keepMeshPointsInPlace(Rig& rig, int bone, const Affine& keepInPlace);

// The slot of the mesh `link` of a part in `slot` shares, or -1 if it is gone.
int linkedSlot(const Rig& rig, int slot, const MeshLink& link);

// The mesh part `link` (of a part in `slot`) shares, or null when there is none.
const RegionAttachment* linkedParent(const Rig& rig, int slot, const MeshLink& link);

// True when a mesh of the rig (in any skin) shows the image `imageName`.
bool isMeshImage(const Rig& rig, const std::string& imageName);

// Copies every shared mesh into the parts linked to it, after the shared one changed.
void syncLinkedMeshes(Rig& rig);

// Gives every part that shares a mesh of another slot, which only Spine 4.3 can, a copy of its own.
// Returns true if there was one.
bool unlinkMeshesOfOtherSlots(Rig& rig);
