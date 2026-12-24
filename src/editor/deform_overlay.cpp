#include "editor/deform_overlay.h"

#include <cmath>
#include <functional>
#include <vector>

#include "core/mesh_binding.h"
#include "core/path_attachments.h"
#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float pointRadius = 3.0f;
constexpr float pointHitDistance = 7.0f;
const ImU32 pointColor = IM_COL32(255, 200, 80, 230);
const ImU32 pushedColor = IM_COL32(255, 120, 40, 255);
const ImU32 pointOutline = IM_COL32(20, 22, 28, 200);

// A mesh or path on the stage, with its points where the frame shows them.
struct ShownShape
{
   int slot = -1;
   DeformTarget target;
   const Mesh* mesh = nullptr;            // set for a bending part
   const PathAttachment* path = nullptr;  // set for a path
   VertexOffsets offsets;
   std::vector<Vec2> points;
};

void forEachShownShape(Editor& editor, const std::function<void(const ShownShape&)>& visit)
{
   if (editor.tool != PoseTool::Push)
   {
      return;
   }
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const int skin = editor.shownSkin();
   const WorldPose world = solveWorld(rig, pose, skin);
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      if (const PathAttachment* path = shownPath(rig, pose, slot, skin))
      {
         ShownShape shown{slot, pathDeformTargetOf(rig, slot, path->name, skin), nullptr, path, {}, {}};
         shown.offsets = posePathDeformOf(rig, pose, slot, skin, *path);
         shown.points = shownPathVertices(rig, pose, world, slot, skin, *path);
         visit(shown);
         continue;
      }
      const AttachmentName& name = pose.attachments[slot];
      const RegionAttachment* attachment = name ? rig.resolveAttachment(slot, *name, skin) : nullptr;
      if ((attachment == nullptr) || !attachment->mesh)
      {
         continue;
      }
      ShownShape shown{slot, deformTargetOf(rig, slot, attachment->name, skin), &*attachment->mesh, nullptr, {}, {}};
      shown.offsets = poseDeformOf(rig, pose, slot, skin, *attachment);
      shown.points = meshWorldPoints(*attachment->mesh, world, shown.offsets);
      visit(shown);
   }
}

bool isPushed(const ShownShape& shown, int point)
{
   if (shown.path != nullptr)
   {
      return isPathVertexPushed(*shown.path, shown.offsets, point);
   }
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

// An open path never uses the handle before its first point nor the one after its last.
bool canGrab(const ShownShape& shown, int point)
{
   const int last = static_cast<int>(shown.points.size()) - 1;
   return (shown.path == nullptr) || shown.path->closed || ((point != 0) && (point != last));
}
}  // namespace

void DeformOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const
{
   forEachShownShape(
      editor,
      [&](const ShownShape& shown)
      {
         for (int i = 0; i < static_cast<int>(shown.points.size()); ++i)
         {
            if (!canGrab(shown, i))
            {
               continue;
            }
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
   forEachShownShape(
      editor,
      [&](const ShownShape& shown)
      {
         for (int i = 0; i < static_cast<int>(shown.points.size()); ++i)
         {
            if (!canGrab(shown, i))
            {
               continue;
            }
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
      editor.showStatus("Pick an animation to push points on a frame; Rig mode moves them for good");
      return true;
   }
   editor.beginEdit("push point");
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
   forEachShownShape(
      editor,
      [&](const ShownShape& shown)
      {
         if (isFound || (shown.slot != _drag.slot) || (shown.target != _drag.target) ||
             (_drag.point >= static_cast<int>(shown.points.size())))
         {
            return;
         }
         isFound = true;
         const Rig& rig = editor.rig();
         const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
         const Vec2 target = stage.toRig(io.MousePos);
         VertexOffsets offsets = shown.offsets;
         if (shown.path != nullptr)
         {
            pushPathVertexTo(*shown.path, world.bones, rig.slots[shown.slot].bone, _drag.point, shown.points[_drag.point], target, offsets);
         }
         else
         {
            pushPointTo(*shown.mesh, world, _drag.point, shown.points[_drag.point], target, offsets);
         }
         editor.pushPoints(shown.target, offsets);
      }
   );
   if (!isFound)
   {
      _drag = {};
   }
}
