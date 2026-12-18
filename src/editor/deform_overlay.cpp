#include "editor/deform_overlay.h"

#include <cmath>
#include <functional>
#include <vector>

#include "core/mesh_binding.h"
#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float pointRadius = 3.0f;
constexpr float pointHitDistance = 7.0f;
const ImU32 pointColor = IM_COL32(255, 200, 80, 230);
const ImU32 pushedColor = IM_COL32(255, 120, 40, 255);
const ImU32 pointOutline = IM_COL32(20, 22, 28, 200);

// A mesh on the stage, with its points where the frame shows them.
struct ShownMesh
{
   int slot = -1;
   DeformTarget target;
   const Mesh* mesh = nullptr;
   VertexOffsets offsets;
   std::vector<Vec2> points;
};

void forEachShownMesh(Editor& editor, const std::function<void(const ShownMesh&)>& visit)
{
   if (editor.tool != PoseTool::Push)
   {
      return;
   }
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const WorldPose world = solveWorld(rig, pose);
   const int skin = editor.shownSkin();
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      const AttachmentName& name = pose.attachments[slot];
      const RegionAttachment* attachment = name ? rig.resolveAttachment(slot, *name, skin) : nullptr;
      if ((attachment == nullptr) || !attachment->mesh)
      {
         continue;
      }
      ShownMesh shown{slot, deformTargetOf(rig, slot, attachment->name, skin), &*attachment->mesh, {}, {}};
      shown.offsets = poseDeformOf(rig, pose, slot, skin, *attachment);
      shown.points = meshWorldPoints(*attachment->mesh, world, shown.offsets);
      visit(shown);
   }
}

bool isPushed(const ShownMesh& shown, int point)
{
   if (shown.offsets.empty())
   {
      return false;
   }
   size_t first = 0;
   for (int p = 0; p < point; ++p)
   {
      first += shown.mesh->influences[p].size();
   }
   for (size_t i = 0; i < shown.mesh->influences[point].size(); ++i)
   {
      if (lengthOf(shown.offsets[first + i]) > 1e-6)
      {
         return true;
      }
   }
   return false;
}
}  // namespace

void DeformOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const
{
   forEachShownMesh(
      editor,
      [&](const ShownMesh& shown)
      {
         for (int i = 0; i < static_cast<int>(shown.points.size()); ++i)
         {
            const ImVec2 p = stage.toScreen(shown.points[i]);
            const bool isGrabbed = (shown.slot == _drag.slot) && (i == _drag.point);
            const float radius = theme::px(isGrabbed ? pointRadius + 1.5f : pointRadius);
            draw->AddCircleFilled(p, radius + 1, pointOutline);
            draw->AddCircleFilled(p, radius, isPushed(shown, i) ? pushedColor : pointColor);
         }
      }
   );
}

DeformOverlay::Grab DeformOverlay::pointUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   Grab best;
   float bestDistance = theme::px(pointHitDistance);
   forEachShownMesh(
      editor,
      [&](const ShownMesh& shown)
      {
         for (int i = 0; i < static_cast<int>(shown.points.size()); ++i)
         {
            const ImVec2 p = stage.toScreen(shown.points[i]);
            const float d = std::hypot(p.x - mouse.x, p.y - mouse.y);
            if (d < bestDistance)
            {
               bestDistance = d;
               best = {shown.slot, shown.target, i};
            }
         }
      }
   );
   return best;
}

bool DeformOverlay::handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (_drag.slot >= 0)
   {
      dragPoint(editor, stage);
      return true;
   }
   if (!isCanvasHovered)
   {
      return false;
   }
   const Grab point = pointUnderMouse(editor, stage);
   if (point.slot < 0)
   {
      // Elsewhere the push tool does nothing, so a near miss does not turn a bone.
      return (editor.tool == PoseTool::Push) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
   }
   ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
   if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      return false;
   }
   if (editor.animation() == nullptr)
   {
      editor.showStatus("Pick an animation to push mesh points on a frame; Rig mode's mesh tool (M) moves them for good");
      return true;
   }
   editor.beginEdit("push mesh point");
   _drag = point;
   return true;
}

void DeformOverlay::dragPoint(Editor& editor, const StageMapping& stage)
{
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag = {};
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return;
   }
   bool isFound = false;
   forEachShownMesh(
      editor,
      [&](const ShownMesh& shown)
      {
         if (isFound || (shown.slot != _drag.slot) || (shown.target != _drag.target) ||
             (_drag.point >= static_cast<int>(shown.points.size())))
         {
            return;
         }
         isFound = true;
         const Rig& rig = editor.rig();
         VertexOffsets offsets = shown.offsets;
         pushPointTo(
            *shown.mesh, solveWorld(rig, editor.pose()), _drag.point, shown.points[_drag.point], stage.toRig(io.MousePos), offsets
         );
         editor.pushMeshPoints(shown.target, offsets);
      }
   );
   if (!isFound)
   {
      _drag = {};
   }
}
