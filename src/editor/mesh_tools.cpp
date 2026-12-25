#include "editor/mesh_tools.h"

#include <algorithm>
#include <cmath>

#include "core/mesh_binding.h"
#include "core/mesh_edits.h"
#include "core/mesh_weights.h"
#include "editor/editor.h"
#include "editor/rig_stage.h"
#include "editor/theme.h"

namespace
{
constexpr float pointRadius = 3.5f;
constexpr float pointHitDistance = 8.0f;
constexpr float wireWidth = 1.0f;
constexpr float weightOpacity = 0.75f;

float distance(ImVec2 a, ImVec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

const Mesh* pickedMesh(Editor& editor)
{
   const RegionAttachment* picture = editor.isRigMode() ? editor.pickedPicture() : nullptr;
   return ((picture != nullptr) && picture->mesh) ? &*picture->mesh : nullptr;
}

std::vector<ImVec2> screenPoints(const StageView& stage, const std::vector<Vec2>& points)
{
   std::vector<ImVec2> screen;
   screen.reserve(points.size());
   for (const Vec2& p : points)
   {
      screen.push_back(stage.toScreen(p));
   }
   return screen;
}

// Weight 0 is blue, 1 red, through green and yellow, as in most tools' weight views.
ImU32 heatColor(double weight)
{
   const float w = static_cast<float>(std::clamp(weight, 0.0, 1.0));
   const float r = std::clamp((w - 0.5f) * 4.0f, 0.0f, 1.0f);
   const float g = (w < 0.5f) ? std::clamp(w * 4.0f, 0.0f, 1.0f) : std::clamp((1.0f - w) * 4.0f, 0.0f, 1.0f);
   const float b = std::clamp((0.5f - w) * 4.0f, 0.0f, 1.0f);
   return ImGui::ColorConvertFloat4ToU32({r, g, b, weightOpacity});
}

bool isSelected(const std::vector<int>& points, int point)
{
   return std::ranges::find(points, point) != points.end();
}

// Rig units per screen pixel on the stage.
double rigPerPixel(const StageView& stage)
{
   return lengthOf(stage.toRig({1, 0}) - stage.toRig({0, 0}));
}

void drawWire(ImDrawList* draw, const Mesh& mesh, const std::vector<ImVec2>& points)
{
   for (size_t t = 0; (t + 2) < mesh.triangles.size(); t += 3)
   {
      const ImVec2 a = points[mesh.triangles[t]];
      const ImVec2 b = points[mesh.triangles[t + 1]];
      const ImVec2 c = points[mesh.triangles[t + 2]];
      draw->AddTriangle(a, b, c, theme::color(theme::colors().meshWire), theme::px(wireWidth));
   }
}
}  // namespace

void drawMeshPicture(ImDrawList* draw, ImTextureID texture, const Mesh& mesh, const std::vector<ImVec2>& points, ImU32 tint)
{
   const int count = static_cast<int>(points.size());
   draw->PushTextureID(texture);
   draw->PrimReserve(static_cast<int>(mesh.triangles.size()), count);
   const auto first = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
   for (int i = 0; i < count; ++i)
   {
      draw->PrimWriteVtx(points[i], {static_cast<float>(mesh.uvs[i].x), static_cast<float>(mesh.uvs[i].y)}, tint);
   }
   for (int index : mesh.triangles)
   {
      draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + index));
   }
   draw->PopTextureID();
}

std::optional<Vec2> meshPictureSpot(const Mesh& mesh, const std::vector<Vec2>& points, Vec2 spot)
{
   for (size_t t = 0; (t + 2) < mesh.triangles.size(); t += 3)
   {
      const int ia = mesh.triangles[t];
      const int ib = mesh.triangles[t + 1];
      const int ic = mesh.triangles[t + 2];
      const Vec2 a = points[ia];
      const Vec2 b = points[ib];
      const Vec2 c = points[ic];
      const double area = ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
      if (std::abs(area) < 1e-12)
      {
         continue;
      }
      const double u = (((b.x - spot.x) * (c.y - spot.y)) - ((b.y - spot.y) * (c.x - spot.x))) / area;
      const double v = (((c.x - spot.x) * (a.y - spot.y)) - ((c.y - spot.y) * (a.x - spot.x))) / area;
      const double w = 1.0 - u - v;
      if ((u >= 0) && (v >= 0) && (w >= 0))
      {
         return (mesh.uvs[ia] * u) + (mesh.uvs[ib] * v) + (mesh.uvs[ic] * w);
      }
   }
   return std::nullopt;
}

void MeshTools::draw(Editor& editor, const StageView& stage, ImDrawList* draw) const
{
   const Mesh* mesh = pickedMesh(editor);
   if (mesh == nullptr)
   {
      return;
   }
   if (editor.rigTool == RigTool::Weights)
   {
      drawWeights(editor, stage, draw);
      return;
   }
   const std::vector<ImVec2> points = screenPoints(stage, meshWorldPoints(*mesh, setupWorld(editor.rig())));
   const std::vector<int> selected = editor.selectedMeshPoints();
   drawWire(draw, *mesh, points);
   for (int i = 0; i < static_cast<int>(points.size()); ++i)
   {
      const bool isHovered =
         (i == _dragPoint) || ((_dragPoint < 0) && (distance(points[i], ImGui::GetMousePos()) < theme::px(pointHitDistance)));
      const float radius = theme::px(isHovered ? pointRadius + 1.5f : pointRadius);
      draw->AddCircleFilled(points[i], radius + 1, theme::color(theme::colors().pointOutline));
      draw->AddCircleFilled(
         points[i],
         radius,
         (i < mesh->hullLength) ? theme::color(theme::colors().meshWire, 1.0f / theme::colors().meshWire.w)
                                : theme::color(theme::colors().meshPoint)
      );
      if (isSelected(selected, i))
      {
         draw->AddCircle(points[i], radius + theme::px(3), theme::color(theme::colors().accent), 0, theme::px(2));
      }
   }
}

void MeshTools::drawWeights(Editor& editor, const StageView& stage, ImDrawList* draw) const
{
   const Mesh& mesh = *pickedMesh(editor);
   const std::vector<ImVec2> points = screenPoints(stage, meshWorldPoints(mesh, setupWorld(editor.rig())));
   const std::vector<double> weights = weightsOf(mesh, editor.brushBone());
   const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
   draw->PrimReserve(static_cast<int>(mesh.triangles.size()), static_cast<int>(points.size()));
   const auto first = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
   for (size_t i = 0; i < points.size(); ++i)
   {
      draw->PrimWriteVtx(points[i], white, heatColor(weights[i]));
   }
   for (int index : mesh.triangles)
   {
      draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + index));
   }
   drawWire(draw, mesh, points);
   const ImU32 brushColor = theme::color(theme::colors().text, 0.8f);
   draw->AddCircle(ImGui::GetMousePos(), theme::px(editor.meshSettings.brushRadius), brushColor, 0, theme::px(1.5f));
}

int MeshTools::pointAt(Editor& editor, const StageView& stage, ImVec2 screen) const
{
   const Mesh* mesh = pickedMesh(editor);
   if (mesh == nullptr)
   {
      return -1;
   }
   const std::vector<Vec2> points = meshWorldPoints(*mesh, setupWorld(editor.rig()));
   int best = -1;
   float bestDistance = theme::px(pointHitDistance);
   for (int i = 0; i < static_cast<int>(points.size()); ++i)
   {
      const float d = distance(stage.toScreen(points[i]), screen);
      if (d < bestDistance)
      {
         bestDistance = d;
         best = i;
      }
   }
   return best;
}

bool MeshTools::handleMouse(Editor& editor, const StageView& stage, bool isCanvasHovered)
{
   if ((_dragPoint < 0) && !_isPainting && (!isCanvasHovered || (pickedMesh(editor) == nullptr)))
   {
      return false;
   }
   return (editor.rigTool == RigTool::Weights) ? handleBrush(editor, stage) : handlePoints(editor, stage);
}

bool MeshTools::handlePoints(Editor& editor, const StageView& stage)
{
   if (_dragPoint >= 0)
   {
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
         if (!_hasMoved)
         {
            select(editor, _dragPoint);
         }
         _dragPoint = -1;
         _before.reset();
         return true;
      }
      const ImGuiIO& io = ImGui::GetIO();
      if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
      {
         return true;
      }
      if (!_hasMoved)
      {
         editor.beginEdit("move mesh point");
         _hasMoved = true;
      }
      const Vec2 target = stage.toRig(io.MousePos);
      const int point = _dragPoint;
      const Mesh before = *_before;
      editor.changePickedMesh(
         [&](Mesh& mesh)
         {
            mesh = before;
            movePointOnPicture(editor.rig(), mesh, before, point, target);
         }
      );
      return true;
   }
   const ImVec2 mouse = ImGui::GetMousePos();
   const int point = pointAt(editor, stage, mouse);
   if (point >= 0)
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
   }
   if ((point >= 0) && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
   {
      Mesh trial = *pickedMesh(editor);
      if (!removePoint(editor.rig(), trial, point))
      {
         editor.showStatus("The outline needs at least three points");
         return true;
      }
      editor.beginEdit("remove mesh point");
      editor.changePickedMesh([&](Mesh& mesh) { removePoint(editor.rig(), mesh, point); });
      editor.selectMeshPoints({});
      return true;
   }
   if ((point >= 0) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      _dragPoint = point;
      _hasMoved = false;
      _before = *pickedMesh(editor);
      return true;
   }
   if ((point < 0) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
   {
      Mesh trial = *pickedMesh(editor);
      const Vec2 target = stage.toRig(mouse);
      if (addPoint(editor.rig(), trial, target) < 0)
      {
         return false;
      }
      editor.beginEdit("add mesh point");
      editor.changePickedMesh([&](Mesh& mesh) { addPoint(editor.rig(), mesh, target); });
      return true;
   }
   // A press on the picked part itself does nothing in this tool, so a slip does not pick another.
   const bool isOnMesh =
      meshPictureSpot(*pickedMesh(editor), meshWorldPoints(*pickedMesh(editor), setupWorld(editor.rig())), stage.toRig(mouse)).has_value();
   return isOnMesh && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

bool MeshTools::handleBrush(Editor& editor, const StageView& stage)
{
   if (_isPainting)
   {
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
         _isPainting = false;
         return true;
      }
      const ImGuiIO& io = ImGui::GetIO();
      if ((io.MouseDelta.x != 0) || (io.MouseDelta.y != 0))
      {
         paint(editor, stage);
      }
      return true;
   }
   if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      return false;
   }
   if (editor.meshSettings.isPickingBone || ImGui::GetIO().KeyAlt)
   {
      pickBone(editor, stage);
      return true;
   }
   const Mesh& mesh = *pickedMesh(editor);
   const std::vector<Vec2> points = meshWorldPoints(mesh, setupWorld(editor.rig()));
   const Vec2 mouse = stage.toRig(ImGui::GetMousePos());
   const double reach = editor.meshSettings.brushRadius * rigPerPixel(stage);
   const bool isNearMesh = std::ranges::any_of(points, [&](Vec2 p) { return lengthOf(p - mouse) <= reach; });
   if (!isNearMesh)
   {
      return false;
   }
   editor.beginEdit("paint weights");
   _isPainting = true;
   paint(editor, stage);
   return true;
}

// A click selects the point; with Shift it is added to the selection, or taken out of it.
void MeshTools::select(Editor& editor, int point) const
{
   std::vector<int> selected = editor.selectedMeshPoints();
   if (!ImGui::GetIO().KeyShift)
   {
      selected.clear();
   }
   if (isSelected(selected, point))
   {
      std::erase(selected, point);
   }
   else
   {
      selected.push_back(point);
   }
   editor.selectMeshPoints(std::move(selected));
}

// The bound bone nearest the click becomes the brush's bone.
void MeshTools::pickBone(Editor& editor, const StageView& stage) const
{
   editor.meshSettings.isPickingBone = false;
   const int bone = nearestBoneTo(editor.rig(), stage.toRig(ImGui::GetMousePos()), boundBones(*pickedMesh(editor)));
   if (bone >= 0)
   {
      editor.meshSettings.brushBone = bone;
      editor.showStatus("The weight brush paints " + editor.rig().bones[bone].name);
   }
}

void MeshTools::paint(Editor& editor, const StageView& stage)
{
   const MeshSettings& settings = editor.meshSettings;
   WeightBrush brush = settings.brush;
   if (ImGui::GetIO().KeyShift && (brush != WeightBrush::Smooth))
   {
      brush = (brush == WeightBrush::More) ? WeightBrush::Less : WeightBrush::More;
   }
   const WeightDab dab{
      brush, editor.brushBone(), stage.toRig(ImGui::GetMousePos()), settings.brushRadius * rigPerPixel(stage), settings.brushStrength
   };
   const int slot = editor.selectedPart();
   editor.changePickedMesh([&](Mesh& mesh) { paintWeights(editor.rig(), slot, mesh, dab); });
}
