#include "editor/outline_overlay.h"

#include <algorithm>
#include <cmath>

#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float cornerRadius = 4.0f;
constexpr float cornerHitDistance = 8.0f;
constexpr float edgeHitDistance = 6.0f;
constexpr float outlineWidth = 1.5f;
constexpr float selectedOutlineWidth = 2.0f;

float distance(ImVec2 a, ImVec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
   const ImVec2 ab{b.x - a.x, b.y - a.y};
   const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
   const float t = (lengthSquared > 0) ? std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lengthSquared, 0.0f, 1.0f) : 0.0f;
   return distance(p, {a.x + ab.x * t, a.y + ab.y * t});
}

bool isEditable(Editor& editor, const PlacedOutline& outline)
{
   return editor.rig().slots[outline.slot].bone == editor.selectedBone();
}
}  // namespace

void OutlineOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const
{
   if (!isVisible(editor))
   {
      return;
   }
   const Look colors = look();
   for (const PlacedOutline& outline : shownOutlines(editor))
   {
      std::vector<ImVec2> points;
      for (const Vec2& p : outline.points)
      {
         points.push_back(stage.toScreen(p));
      }
      const int count = static_cast<int>(points.size());
      const bool editable = isEditable(editor, outline);
      if (colors.fillShare > 0)
      {
         draw->AddConcavePolyFilled(points.data(), count, theme::color(colors.line, colors.fillShare));
      }
      draw->AddPolyline(
         points.data(), count, theme::color(colors.line), ImDrawFlags_Closed, editable ? selectedOutlineWidth : outlineWidth
      );
      if (!editable)
      {
         continue;
      }
      for (const ImVec2& p : points)
      {
         draw->AddCircleFilled(p, cornerRadius, theme::color(colors.corner));
         draw->AddCircle(p, cornerRadius, theme::color(colors.line));
      }
   }
}

OutlineOverlay::Grab OutlineOverlay::cornerUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   for (const PlacedOutline& outline : shownOutlines(editor))
   {
      for (size_t i = 0; isEditable(editor, outline) && (i < outline.points.size()); ++i)
      {
         if (distance(mouse, stage.toScreen(outline.points[i])) < cornerHitDistance)
         {
            return {outline, static_cast<int>(i)};
         }
      }
   }
   return {};
}

OutlineOverlay::Grab OutlineOverlay::edgeUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   for (const PlacedOutline& outline : shownOutlines(editor))
   {
      const size_t count = outline.points.size();
      for (size_t i = 0; isEditable(editor, outline) && (i < count); ++i)
      {
         const ImVec2 a = stage.toScreen(outline.points[i]);
         const ImVec2 b = stage.toScreen(outline.points[(i + 1) % count]);
         if (distanceToSegment(mouse, a, b) < edgeHitDistance)
         {
            return {outline, static_cast<int>(i)};
         }
      }
   }
   return {};
}

bool OutlineOverlay::handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (_drag.corner >= 0)
   {
      dragCorner(editor, stage);
      return true;
   }
   if (!isVisible(editor) || !isCanvasHovered)
   {
      return false;
   }
   const Grab corner = cornerUnderMouse(editor, stage);
   if (corner.corner >= 0)
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
      {
         if (corner.outline.points.size() <= minimumOutlineCorners)
         {
            editor.showStatus(std::string("A ") + noun() + " needs at least three corners");
            return true;
         }
         editor.beginEdit(std::string("remove ") + noun() + " corner");
         removeCorner(editor, corner.outline, corner.corner);
         return true;
      }
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
         editor.beginEdit(std::string("move ") + noun() + " corner");
         _drag = corner;
         return true;
      }
      return false;
   }
   const Grab edge = edgeUnderMouse(editor, stage);
   if ((edge.corner >= 0) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
   {
      editor.beginEdit(std::string("add ") + noun() + " corner");
      insertCorner(editor, edge.outline, edge.corner, stage.toRig(ImGui::GetMousePos()));
      return true;
   }
   return false;
}

void OutlineOverlay::dragCorner(Editor& editor, const StageMapping& stage)
{
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag = {};
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x != 0) || (io.MouseDelta.y != 0))
   {
      moveCorner(editor, _drag.outline, _drag.corner, stage.toRig(io.MousePos));
   }
}
