#pragma once

#include <string>
#include <vector>

#include "core/pose.h"
#include "core/rig.h"

// Paths as slots show them: the default skin's or a skin's own, pushed by deform keys (Spine's
// "deform" timelines of path attachments).

// The path `slot` shows on `pose` when wearing `skin`, or null.
const PathAttachment* shownPath(const Rig& rig, const Pose& pose, int slot, int skin);

// The deform timeline that pushes the path `name` that `slot` shows in `skin`: the skin's own
// path's, else the default skin's.
DeformTarget pathDeformTargetOf(const Rig& rig, int slot, const std::string& name, int skin);

// The path a deform timeline pushes, or null when the rig has no such path.
const PathAttachment* deformedPath(const Rig& rig, const DeformTarget& target);

// The offsets `pose` pushes `slot`'s path `path` with, as `skin` shows it; empty if none.
VertexOffsets posePathDeformOf(const Rig& rig, const Pose& pose, int slot, int skin, const PathAttachment& path);

// The vertices of `slot`'s path `path` in rig space on `world`, pushed as `pose` pushes them.
std::vector<Vec2>
shownPathVertices(const Rig& rig, const Pose& pose, const WorldPose& world, int slot, int skin, const PathAttachment& path);

// Calls `visit(slot, path)` for every path, in the default skin and every other; `RigType` is
// `Rig` or `const Rig`.
template <typename RigType, typename Visit>
void forEachPath(RigType& rig, Visit&& visit)
{
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      for (auto& path : rig.slots[slot].paths)
      {
         visit(slot, path);
      }
   }
   for (auto& skin : rig.skins)
   {
      for (auto& entry : skin.paths)
      {
         visit(entry.slot, entry.path);
      }
   }
}
