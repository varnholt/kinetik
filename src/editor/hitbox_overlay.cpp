#include "editor/hitbox_overlay.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/hitboxes.h"
#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float cornerRadius = 4.0f;
constexpr float cornerHitDistance = 8.0f;
constexpr float edgeHitDistance = 6.0f;
constexpr float outlineWidth = 1.5f;
constexpr float selectedOutlineWidth = 2.0f;
constexpr float hitboxFillShare = 0.18f;  // of the outline's opacity
// Spine draws bounding boxes green; games' hitbox views mostly do too.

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

std::vector<PlacedHitbox> shownHitboxes(Editor& editor)
{
   // As drawn: with the sway of the frame shown.
   const Rig& rig = editor.rig();
   const Pose& pose = editor.shownPose();
   return visibleHitboxes(rig, pose, solveWorld(rig, pose, editor.shownSkin()));
}

bool isEditable(Editor& editor, const PlacedHitbox& hitbox)
{
   return editor.rig().slots[hitbox.slot].bone == editor.selectedBone();
}

// A point in rig space, in the bone space of the slot's bone on the frame shown.
Vec2 toBoneSpace(Editor& editor, int slot, Vec2 rigPoint)
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.shownPose(), editor.shownSkin());
   return world.bones[rig.slots[slot].bone].inverse().apply(rigPoint);
}

const BoundingBoxAttachment* findBox(Editor& editor, int slot, const std::string& name)
{
   return editor.rig().findBoundingBox(slot, name);
}
}  // namespace

void HitboxOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const
{
   if (!editor.view.showHitboxes)
   {
      return;
   }
   for (const PlacedHitbox& hitbox : shownHitboxes(editor))
   {
      std::vector<ImVec2> points;
      for (const Vec2& p : hitbox.points)
      {
         points.push_back(stage.toScreen(p));
      }
      const bool editable = isEditable(editor, hitbox);
      draw->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), theme::color(theme::colors().hitbox, hitboxFillShare));
      draw->AddPolyline(
         points.data(),
         static_cast<int>(points.size()),
         theme::color(theme::colors().hitbox),
         ImDrawFlags_Closed,
         editable ? selectedOutlineWidth : outlineWidth
      );
      if (!editable)
      {
         continue;
      }
      for (const ImVec2& p : points)
      {
         draw->AddCircleFilled(p, cornerRadius, theme::color(theme::colors().hitboxCorner));
         draw->AddCircle(p, cornerRadius, theme::color(theme::colors().hitbox));
      }
   }
}

HitboxOverlay::Grab HitboxOverlay::cornerUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   for (const PlacedHitbox& hitbox : shownHitboxes(editor))
   {
      if (!isEditable(editor, hitbox))
      {
         continue;
      }
      for (size_t i = 0; i < hitbox.points.size(); ++i)
      {
         if (distance(mouse, stage.toScreen(hitbox.points[i])) < cornerHitDistance)
         {
            return {hitbox.slot, hitbox.name, static_cast<int>(i)};
         }
      }
   }
   return {};
}

HitboxOverlay::Grab HitboxOverlay::edgeUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   for (const PlacedHitbox& hitbox : shownHitboxes(editor))
   {
      if (!isEditable(editor, hitbox))
      {
         continue;
      }
      const size_t count = hitbox.points.size();
      for (size_t i = 0; i < count; ++i)
      {
         const ImVec2 a = stage.toScreen(hitbox.points[i]);
         const ImVec2 b = stage.toScreen(hitbox.points[(i + 1) % count]);
         if (distanceToSegment(mouse, a, b) < edgeHitDistance)
         {
            return {hitbox.slot, hitbox.name, static_cast<int>(i)};
         }
      }
   }
   return {};
}

bool HitboxOverlay::handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (_drag.slot >= 0)
   {
      dragCorner(editor, stage);
      return true;
   }
   if (!editor.view.showHitboxes || !isCanvasHovered)
   {
      return false;
   }
   const Grab corner = cornerUnderMouse(editor, stage);
   if (corner.slot >= 0)
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
      {
         removeCorner(editor, corner);
         return true;
      }
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
         editor.beginEdit("move hitbox corner");
         _drag = corner;
         return true;
      }
      return false;
   }
   const Grab edge = edgeUnderMouse(editor, stage);
   if ((edge.slot >= 0) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
   {
      insertCorner(editor, stage, edge);
      return true;
   }
   return false;
}

void HitboxOverlay::dragCorner(Editor& editor, const StageMapping& stage)
{
   const BoundingBoxAttachment* box = findBox(editor, _drag.slot, _drag.name);
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || (box == nullptr) || (_drag.corner >= static_cast<int>(box->vertices.size())))
   {
      _drag = {};
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return;
   }
   std::vector<Vec2> corners = box->vertices;
   corners[_drag.corner] = toBoneSpace(editor, _drag.slot, stage.toRig(io.MousePos));
   editor.setHitboxCorners(_drag.slot, _drag.name, corners);
}

void HitboxOverlay::insertCorner(Editor& editor, const StageMapping& stage, const Grab& edge)
{
   const BoundingBoxAttachment* box = findBox(editor, edge.slot, edge.name);
   if (box == nullptr)
   {
      return;
   }
   std::vector<Vec2> corners = box->vertices;
   corners.insert(corners.begin() + edge.corner + 1, toBoneSpace(editor, edge.slot, stage.toRig(ImGui::GetMousePos())));
   editor.beginEdit("add hitbox corner");
   editor.setHitboxCorners(edge.slot, edge.name, corners);
}

void HitboxOverlay::removeCorner(Editor& editor, const Grab& corner)
{
   const BoundingBoxAttachment* box = findBox(editor, corner.slot, corner.name);
   if ((box == nullptr) || (box->vertices.size() <= minimumHitboxCorners))
   {
      editor.showStatus("A hitbox needs at least three corners");
      return;
   }
   std::vector<Vec2> corners = box->vertices;
   corners.erase(corners.begin() + corner.corner);
   editor.beginEdit("remove hitbox corner");
   editor.setHitboxCorners(corner.slot, corner.name, corners);
}
