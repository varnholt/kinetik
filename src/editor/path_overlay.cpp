#include "editor/path_overlay.h"

#include <cmath>
#include <limits>

#include "core/path_attachments.h"
#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float curveWidth = 2.0f;
constexpr float handleLineWidth = 1.0f;
constexpr float pointHalfSize = 4.0f;
constexpr float handleRadius = 3.5f;
constexpr float hitDistance = 9.0f;
constexpr float handlePullDistance = 4.0f;     // a shorter drag is a click: the point gets round handles
constexpr double autoHandleShare = 1.0 / 6.0;  // Catmull-Rom: a sixth of the way between the neighbours
constexpr double endHandleShare = 1.0 / 3.0;   // the end of an open path aims at its neighbour
constexpr int pointVertex = 1;                 // a point's own vertex sits between its handles
constexpr float draftShare = 0.65f;            // a path still being drawn, of a finished one's opacity
// Spine draws paths orange; the same colour marks them here.

float distance(ImVec2 a, ImVec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

// An open path never uses the handle before its first point nor the one after its last.
bool isUsedVertex(const PathAttachment& path, int vertex)
{
   const int last = static_cast<int>(path.vertices.size()) - 1;
   return path.closed || ((vertex != 0) && (vertex != last));
}

void addCurve(ImDrawList* draw, const StageMapping& stage, const PathCurve& curve, ImU32 color)
{
   draw->AddBezierCubic(
      stage.toScreen(curve.start),
      stage.toScreen(curve.startHandle),
      stage.toScreen(curve.endHandle),
      stage.toScreen(curve.end),
      color,
      theme::px(curveWidth)
   );
}
}  // namespace

void PathOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      if (const PathAttachment* path = shownPath(rig, pose, slot, editor.shownSkin()))
      {
         drawPath(editor, draw, stage, slot, *path);
      }
   }
   drawDraft(draw, stage);
}

void PathOverlay::drawPath(Editor& editor, ImDrawList* draw, const StageMapping& stage, int slot, const PathAttachment& path) const
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const int skin = editor.shownSkin();
   const std::vector<Vec2> vertices = shownPathVertices(rig, pose, solveWorld(rig, pose, skin), slot, skin, path);
   for (const PathCurve& curve : pathCurves(vertices, path.closed))
   {
      addCurve(draw, stage, curve, theme::color(theme::colors().path));
   }
   if (!editor.isRigMode())
   {
      return;
   }
   const bool isPicked = slot == editor.selectedPathSlot();
   for (int v = 0; v < static_cast<int>(vertices.size()); ++v)
   {
      const ImVec2 at = stage.toScreen(vertices[v]);
      const int point = (v / verticesPerPathPoint) * verticesPerPathPoint + pointVertex;
      if (v == point)
      {
         const float half = theme::px(pointHalfSize);
         draw->AddRectFilled(
            {at.x - half, at.y - half},
            {at.x + half, at.y + half},
            isPicked ? theme::color(theme::colors().key) : theme::color(theme::colors().path)
         );
      }
      else if (isUsedVertex(path, v))
      {
         draw->AddLine(stage.toScreen(vertices[point]), at, theme::color(theme::colors().pathHandle), theme::px(handleLineWidth));
         draw->AddCircle(at, theme::px(handleRadius), theme::color(theme::colors().pathHandle));
      }
   }
}

void PathOverlay::drawDraft(ImDrawList* draw, const StageMapping& stage) const
{
   if (_draft.empty())
   {
      return;
   }
   std::vector<Vec2> vertices;
   for (const PathPointPlacement& p : draftPlacements(false))
   {
      vertices.insert(vertices.end(), {p.handleBefore, p.point, p.handleAfter});
   }
   for (const PathCurve& curve : pathCurves(vertices, false))
   {
      addCurve(draw, stage, curve, theme::color(theme::colors().path, draftShare));
   }
   const float half = theme::px(pointHalfSize);
   for (const DraftPoint& p : _draft)
   {
      const ImVec2 at = stage.toScreen(p.point);
      draw->AddRectFilled({at.x - half, at.y - half}, {at.x + half, at.y + half}, theme::color(theme::colors().path));
      if (p.hasOwnHandles)
      {
         const ImVec2 after = stage.toScreen(p.handleAfter);
         const ImVec2 before{(2 * at.x) - after.x, (2 * at.y) - after.y};
         draw->AddLine(before, after, theme::color(theme::colors().pathHandle), theme::px(handleLineWidth));
      }
   }
}

bool PathOverlay::handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (editor.rigTool == RigTool::Path)
   {
      return handleDrawing(editor, stage, isCanvasHovered);
   }
   if (!_draft.empty())
   {
      finishDraft(editor, false);
   }
   return handleVertexDrag(editor, stage, isCanvasHovered);
}

bool PathOverlay::handleDrawing(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   const ImVec2 mouse = ImGui::GetMousePos();
   const bool isTyping = ImGui::GetIO().WantTextInput;
   if (!isTyping && ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      _draft.clear();
      _isPullingHandle = false;
   }
   if (!isTyping && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
   {
      finishDraft(editor, false);
   }
   if (isCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      const float hit = theme::px(hitDistance);
      const bool canFinish = _draft.size() >= 2;
      if (canFinish && (distance(mouse, stage.toScreen(_draft.front().point)) <= hit))
      {
         finishDraft(editor, true);
         return true;
      }
      if (canFinish && (distance(mouse, stage.toScreen(_draft.back().point)) <= hit))
      {
         finishDraft(editor, false);
         return true;
      }
      const Vec2 point = stage.toRig(mouse);
      _draft.push_back({point, point, false});
      _isPullingHandle = true;
   }
   if (_isPullingHandle)
   {
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
         _isPullingHandle = false;
      }
      else if (distance(mouse, stage.toScreen(_draft.back().point)) >= theme::px(handlePullDistance))
      {
         _draft.back().handleAfter = stage.toRig(mouse);
         _draft.back().hasOwnHandles = true;
      }
   }
   if (isCanvasHovered && !_draft.empty())
   {
      ImGui::SetTooltip(
         "%s",
         (_draft.size() < 2) ? "Click the next point" : "Click the first point to close the path, the last one (or Enter) to finish it"
      );
   }
   return isCanvasHovered || _isPullingHandle;
}

bool PathOverlay::handleVertexDrag(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (_drag.slot < 0)
   {
      if (!isCanvasHovered)
      {
         return false;
      }
      const Grab grab = vertexUnderMouse(editor, stage);
      if (grab.slot < 0)
      {
         return false;
      }
      ImGui::SetTooltip(
         "%s", ((grab.vertex % verticesPerPathPoint) == pointVertex) ? "Drag the path's point" : "Drag the handle; Alt keeps the other one"
      );
      if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
         return true;
      }
      _drag = grab;
      _hasMoved = false;
      editor.selectPath(grab.slot);
      return true;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag = {};
      return true;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return true;
   }
   if (!_hasMoved)
   {
      editor.beginEdit("move path point");
      _hasMoved = true;
   }
   const Grab grab = _drag;
   const Vec2 target = stage.toRig(io.MousePos);
   const int skin = editor.shownSkin();
   editor.changeRig([&] { movePathVertex(editor.project().spine.rig, grab.slot, grab.path, skin, grab.vertex, target, io.KeyAlt); });
   return true;
}

PathOverlay::Grab PathOverlay::vertexUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const int skin = editor.shownSkin();
   const WorldPose world = solveWorld(rig, pose, skin);
   const ImVec2 mouse = ImGui::GetMousePos();
   Grab best;
   float bestDistance = theme::px(hitDistance);
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      const PathAttachment* path = shownPath(rig, pose, slot, skin);
      if (path == nullptr)
      {
         continue;
      }
      const std::vector<Vec2> vertices = shownPathVertices(rig, pose, world, slot, skin, *path);
      for (int v = 0; v < static_cast<int>(vertices.size()); ++v)
      {
         const float d = distance(mouse, stage.toScreen(vertices[v]));
         if (isUsedVertex(*path, v) && (d < bestDistance))
         {
            bestDistance = d;
            best = {slot, path->name, v};
         }
      }
   }
   return best;
}

// The drawn points with their handles: pulled-out handles as they are, the others rounded so
// the path runs smoothly through its neighbours (Catmull-Rom).
std::vector<PathPointPlacement> PathOverlay::draftPlacements(bool isClosed) const
{
   std::vector<PathPointPlacement> placements;
   const size_t count = _draft.size();
   for (size_t i = 0; i < count; ++i)
   {
      const DraftPoint& p = _draft[i];
      if (p.hasOwnHandles)
      {
         placements.push_back({p.point, (p.point * 2.0) - p.handleAfter, p.handleAfter});
         continue;
      }
      const bool isFirst = (i == 0) && !isClosed;
      const bool isLast = (i + 1 == count) && !isClosed;
      const Vec2 previous = isFirst ? p.point : _draft[(i + count - 1) % count].point;
      const Vec2 next = isLast ? p.point : _draft[(i + 1) % count].point;
      const Vec2 tangent = (next - previous) * ((isFirst || isLast) ? endHandleShare : autoHandleShare);
      placements.push_back({p.point, p.point - tangent, p.point + tangent});
   }
   return placements;
}

void PathOverlay::finishDraft(Editor& editor, bool isClosed)
{
   const std::vector<PathPointPlacement> placements = draftPlacements(isClosed);
   _draft.clear();
   _isPullingHandle = false;
   if (placements.size() < 2)
   {
      return;
   }
   // The path moves with the bone that is picked, else with the whole character.
   const int picked = editor.selectedBone();
   int slot = -1;
   editor.editRig(
      "draw path",
      [&]
      {
         const int parent = (picked >= 0) ? picked : ensureRootBone(editor.project());
         slot = addPath(editor.project(), parent, placements, isClosed);
      }
   );
   editor.selectPath(slot);
   editor.rigTool = RigTool::Arrange;
   editor.showStatus(
      "Drew " + editor.rig().slots[slot].name + ". Pick the first bone of a tail or rope and press Shift+F to make it follow the path."
   );
}
