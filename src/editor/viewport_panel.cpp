#include "editor/viewport_panel.h"

#include <cmath>

#include "editor/editor.h"

namespace
{
constexpr float handleRadius = 9.0f;
constexpr float boneHitDistance = 7.0f;
constexpr float minimumGridSpacing = 6.0f;
constexpr double rotateSnapDegrees = 5.0;
constexpr double nudgeRotateDegrees = 5.0;
constexpr int chainLength = 2;
constexpr int longChainLength = 3;
const ImU32 boneColor = IM_COL32(120, 200, 255, 200);
const ImU32 selectedColor = IM_COL32(255, 220, 80, 255);
const ImU32 hoverColor = IM_COL32(255, 255, 255, 255);
const ImU32 ikColor = IM_COL32(255, 110, 40, 230);
const ImU32 gridColor = IM_COL32(255, 255, 255, 22);
const ImU32 cellColor = IM_COL32(255, 255, 255, 70);

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
   const ImVec2 ab{b.x - a.x, b.y - a.y};
   const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
   const float t = (lengthSquared > 0) ? std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lengthSquared, 0.0f, 1.0f) : 0.0f;
   const float dx = a.x + ab.x * t - p.x;
   const float dy = a.y + ab.y * t - p.y;
   return std::sqrt(dx * dx + dy * dy);
}

bool isInIkChain(const Rig& rig, int bone, int* target)
{
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      if (std::ranges::find(ik.bones, bone) != ik.bones.end())
      {
         *target = ik.target;
         return true;
      }
   }
   return false;
}
}  // namespace

ImVec2 ViewportPanel::toScreen(Vec2 rigPoint) const
{
   const Vec2 c = _view.apply(rigPoint);
   return {_canvasOrigin.x + static_cast<float>(c.x) * _zoom, _canvasOrigin.y + static_cast<float>(c.y) * _zoom};
}

Vec2 ViewportPanel::toRig(ImVec2 screen) const
{
   const Vec2 canvas{(screen.x - _canvasOrigin.x) / _zoom, (screen.y - _canvasOrigin.y) / _zoom};
   return _view.inverse().apply(canvas);
}

void ViewportPanel::draw(Editor& editor)
{
   ImGui::Begin("Puppet");
   drawToolbar(editor);

   RenderedFrame& frame = editor.current();
   const CellLayout cell = editor.cell();
   const int scale = editor.project().settings.pixel.scale;
   _view = editor.project().canvasView(cell);
   const ImVec2 size{static_cast<float>(frame.large.width), static_cast<float>(frame.large.height)};
   const ImVec2 available = ImGui::GetContentRegionAvail();
   if ((_zoom <= 0) || ImGui::IsKeyPressed(ImGuiKey_Z, false) && ImGui::IsWindowHovered())
   {
      _zoom = std::max(0.05f, std::min(available.x / size.x, available.y / size.y) * 0.95f);
      _pan = {0, 0};
   }
   const ImVec2 areaMin = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("canvas", {std::max(available.x, 1.0f), std::max(available.y, 1.0f)},
                          ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
   _canvasOrigin = {areaMin.x + (available.x - size.x * _zoom) * 0.5f + _pan.x, areaMin.y + (available.y - size.y * _zoom) * 0.5f + _pan.y};

   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(areaMin, {areaMin.x + available.x, areaMin.y + available.y}, true);
   const ImVec2 canvasMax{_canvasOrigin.x + size.x * _zoom, _canvasOrigin.y + size.y * _zoom};
   draw->AddRectFilled(_canvasOrigin, canvasMax, IM_COL32(38, 38, 50, 255));

   // Onion skins: earlier frames red, later frames green.
   if (editor.view.onion.enabled && (editor.animation() != nullptr))
   {
      const int count = editor.animation()->frameCount;
      const int alpha = static_cast<int>(editor.view.onion.opacity * 255);
      for (int d = editor.view.onion.before; d >= 1; --d)
      {
         if (RenderedFrame* f = editor.cachedFrame(((editor.frame() - d) % count + count) % count))
         {
            draw->AddImage(f->largeTexture.id(), _canvasOrigin, canvasMax, {0, 0}, {1, 1}, IM_COL32(255, 90, 90, alpha / d));
         }
      }
      for (int d = editor.view.onion.after; d >= 1; --d)
      {
         if (RenderedFrame* f = editor.cachedFrame((editor.frame() + d) % count))
         {
            draw->AddImage(f->largeTexture.id(), _canvasOrigin, canvasMax, {0, 0}, {1, 1}, IM_COL32(90, 255, 120, alpha / d));
         }
      }
   }
   draw->AddImage(frame.largeTexture.id(), _canvasOrigin, canvasMax);

   // The game's own frame, scaled up, with its origin on the puppet's root.
   int referenceIndex = 0;
   if (Texture* ref = editor.view.showReferenceGhost ? editor.referenceTexture(&referenceIndex) : nullptr)
   {
      const ReferenceAnimation* r = editor.referenceAnimation();
      const float x = (std::floor(static_cast<float>(cell.origin.x)) - static_cast<float>(r->origin.x)) * scale;
      const float y = (std::floor(static_cast<float>(cell.origin.y)) - static_cast<float>(r->origin.y)) * scale;
      const ImVec2 p0{_canvasOrigin.x + x * _zoom, _canvasOrigin.y + y * _zoom};
      const ImVec2 p1{p0.x + ref->width() * scale * _zoom, p0.y + ref->height() * scale * _zoom};
      draw->AddImage(ref->id(), p0, p1, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, static_cast<int>(editor.view.referenceOpacity * 255)));
   }

   const float gridStep = scale * _zoom;
   if (editor.view.showPixelGrid && (gridStep >= minimumGridSpacing))
   {
      for (float x = _canvasOrigin.x; x <= canvasMax.x; x += gridStep)
      {
         draw->AddLine({x, _canvasOrigin.y}, {x, canvasMax.y}, gridColor);
      }
      for (float y = _canvasOrigin.y; y <= canvasMax.y; y += gridStep)
      {
         draw->AddLine({_canvasOrigin.x, y}, {canvasMax.x, y}, gridColor);
      }
   }
   if (editor.view.showCell)
   {
      draw->AddRect(_canvasOrigin, canvasMax, cellColor);
   }
   drawOverlays(editor, draw);
   draw->PopClipRect();

   handleMouse(editor);
   handleNudges(editor);
   ImGui::End();
}

void ViewportPanel::drawToolbar(Editor& editor)
{
   auto toolButton = [&editor](const char* label, PoseTool tool, const char* tip)
   {
      const bool active = editor.tool == tool;
      if (active)
      {
         ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
      }
      if (ImGui::Button(label))
      {
         editor.tool = tool;
      }
      if (active)
      {
         ImGui::PopStyleColor();
      }
      ImGui::SetItemTooltip("%s", tip);
      ImGui::SameLine();
   };
   toolButton("Pose (Q)", PoseTool::Pose, "Drag a bone to rotate it, drag hands and feet (IK), drag the root to move the body. Alt: chain.");
   toolButton("Move (W)", PoseTool::Move, "Drag any bone to move it. Arrow keys: one sprite pixel, Shift+arrows: one art pixel.");
   toolButton("Chain (E)", PoseTool::Chain, "Drag a bone's tip; the bone and its parent bend to follow (Ctrl: three bones).");
   ImGui::Checkbox("Auto key", &editor.autoKey);
   ImGui::SameLine();
   if (ImGui::Button("Key (K)"))
   {
      editor.keyCurrentPose();
   }
   ImGui::SameLine();
   ImGui::Checkbox("Onion", &editor.view.onion.enabled);
   ImGui::SameLine();
   ImGui::Checkbox("Ghost", &editor.view.showReferenceGhost);
   ImGui::SetItemTooltip("Shows the game's own frame (Sprite panel > Reference) behind the puppet. F toggles.");
   ImGui::SameLine();
   ImGui::Checkbox("Grid", &editor.view.showPixelGrid);
   ImGui::SameLine();
   ImGui::Checkbox("Bones", &editor.view.showBones);
   ImGui::SameLine();
   ImGui::Checkbox("Path", &editor.view.showMotionPath);
   ImGui::SameLine();
   if (ImGui::Button("Fit"))
   {
      _zoom = 0;
   }
}

void ViewportPanel::drawOverlays(Editor& editor, ImDrawList* draw)
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose());
   const int selected = editor.selectedBone();

   if (editor.view.showMotionPath && (selected >= 0) && (editor.animation() != nullptr))
   {
      const Animation& a = *editor.animation();
      for (int f = 0; f < a.frameCount; ++f)
      {
         const WorldPose w = solveWorld(rig, samplePose(rig, a, f));
         const ImVec2 p = toScreen(w.tip(selected, rig.bones[selected].length));
         draw->AddCircleFilled(p, (f == editor.frame()) ? 5.0f : 3.0f, IM_COL32(255, 220, 80, (f == editor.frame()) ? 255 : 150));
      }
   }
   if (!editor.view.showBones)
   {
      return;
   }
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const ImU32 color = (bone == selected) ? selectedColor : (bone == _hoverBone) ? hoverColor : boneColor;
      const ImVec2 origin = toScreen(world.origin(bone));
      if (rig.isIkTarget(bone))
      {
         draw->AddCircle(origin, handleRadius, (bone == selected) ? selectedColor : ikColor, 0, 2.5f);
         draw->AddCircleFilled(origin, 3.0f, ikColor);
         continue;
      }
      if (rig.bones[i].length <= 0)
      {
         draw->AddLine({origin.x - 8, origin.y}, {origin.x + 8, origin.y}, color, 2.0f);
         draw->AddLine({origin.x, origin.y - 8}, {origin.x, origin.y + 8}, color, 2.0f);
         continue;
      }
      const ImVec2 tip = toScreen(world.tip(bone, rig.bones[i].length));
      draw->AddLine(origin, tip, color, (bone == selected) ? 3.0f : 2.0f);
      draw->AddCircleFilled(origin, 3.5f, color);
   }
}

int ViewportPanel::boneUnderMouse(Editor& editor) const
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose());
   const ImVec2 mouse = ImGui::GetMousePos();
   int best = -1;
   float bestDistance = boneHitDistance;
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const ImVec2 origin = toScreen(world.origin(bone));
      float d = 0;
      if (rig.isIkTarget(bone) || (rig.bones[i].length <= 0))
      {
         // Handles win over the bones they sit on.
         d = std::hypot(mouse.x - origin.x, mouse.y - origin.y) - (handleRadius - boneHitDistance) - 1.0f;
      }
      else
      {
         d = distanceToSegment(mouse, origin, toScreen(world.tip(bone, rig.bones[i].length)));
      }
      if (d < bestDistance)
      {
         bestDistance = d;
         best = bone;
      }
   }
   return best;
}

void ViewportPanel::handleMouse(Editor& editor)
{
   const ImGuiIO& io = ImGui::GetIO();
   const bool hovered = ImGui::IsItemHovered();
   if (hovered && (io.MouseWheel != 0))
   {
      const float factor = std::pow(1.15f, io.MouseWheel);
      const ImVec2 mouse = io.MousePos;
      const ImVec2 before{(mouse.x - _canvasOrigin.x) / _zoom, (mouse.y - _canvasOrigin.y) / _zoom};
      _zoom = std::clamp(_zoom * factor, 0.05f, 40.0f);
      _pan.x += mouse.x - (_canvasOrigin.x + before.x * _zoom);
      _pan.y += mouse.y - (_canvasOrigin.y + before.y * _zoom);
   }
   if (hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
   {
      _drag.kind = DragKind::Pan;
   }
   if (_drag.kind == DragKind::Pan)
   {
      _pan.x += io.MouseDelta.x;
      _pan.y += io.MouseDelta.y;
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
      {
         _drag.kind = DragKind::None;
      }
      return;
   }

   const Rig& rig = editor.rig();
   if (_drag.kind == DragKind::None)
   {
      _hoverBone = hovered ? boneUnderMouse(editor) : -1;
      if (_hoverBone >= 0)
      {
         ImGui::SetTooltip("%s", rig.bones[_hoverBone].name.c_str());
      }
   }
   if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      editor.selectBone(_hoverBone);
      if (_hoverBone < 0)
      {
         return;
      }
      const WorldPose world = solveWorld(rig, editor.pose());
      _drag = {};
      _drag.bone = _hoverBone;
      _drag.startMouse = toRig(io.MousePos);
      _drag.startOrigin = world.origin(_hoverBone);
      _drag.startRotation = editor.pose().bones[_hoverBone].rotation;
      _drag.startAngle = directionDegrees(_drag.startMouse - _drag.startOrigin);
      int target = -1;
      const bool chain = (editor.tool == PoseTool::Chain) || io.KeyAlt;
      const bool isRoot = rig.bones[_hoverBone].parent < 0;
      if (chain)
      {
         _drag.kind = DragKind::Chain;
      }
      else if ((editor.tool == PoseTool::Move) || rig.isIkTarget(_hoverBone) || isRoot || (rig.bones[_hoverBone].length <= 0))
      {
         _drag.kind = DragKind::Move;
      }
      else if (isInIkChain(rig, _hoverBone, &target))
      {
         _drag.kind = DragKind::MoveIkTarget;
         _drag.target = target;
         _drag.startOrigin = world.origin(target);
      }
      else
      {
         _drag.kind = DragKind::Rotate;
      }
      editor.beginEdit("pose " + rig.bones[_hoverBone].name);
   }
   if (_drag.kind == DragKind::None)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag.kind = DragKind::None;
      return;
   }
   if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return;
   }

   const Vec2 mouse = toRig(io.MousePos);
   Pose pose = editor.pose();
   std::vector<int> changed{_drag.bone};
   switch (_drag.kind)
   {
      case DragKind::Move:
         moveBoneTo(rig, pose, _drag.bone, _drag.startOrigin + (mouse - _drag.startMouse));
         break;
      case DragKind::MoveIkTarget:
         moveBoneTo(rig, pose, _drag.target, _drag.startOrigin + (mouse - _drag.startMouse));
         changed = {_drag.target};
         break;
      case DragKind::Rotate:
      {
         double delta = wrapDegrees(directionDegrees(mouse - _drag.startOrigin) - _drag.startAngle);
         if (io.KeyShift)
         {
            delta = std::round(delta / rotateSnapDegrees) * rotateSnapDegrees;
         }
         pose.bones[_drag.bone].rotation = _drag.startRotation + delta;
         break;
      }
      case DragKind::Chain:
      {
         const int length = io.KeyCtrl ? longChainLength : chainLength;
         reachWithChain(rig, pose, _drag.bone, length, mouse);
         changed.clear();
         for (int b = _drag.bone; (b >= 0) && (static_cast<int>(changed.size()) < length); b = rig.bones[b].parent)
         {
            changed.push_back(b);
         }
         break;
      }
      case DragKind::None:
      case DragKind::Pan:
         return;
   }
   editor.applyPose(pose, changed);
}

void ViewportPanel::handleNudges(Editor& editor)
{
   const int bone = editor.selectedBone();
   if ((bone < 0) || ImGui::GetIO().WantTextInput || ImGui::GetIO().KeyCtrl)
   {
      return;
   }
   const bool fine = ImGui::GetIO().KeyShift;
   const double step = fine ? 1.0 : editor.project().settings.pixel.scale;
   Vec2 move;
   if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
   {
      move.x = -step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
   {
      move.x = step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
   {
      move.y = step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
   {
      move.y = -step;
   }
   double turn = 0;
   if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
   {
      turn = fine ? 1.0 : nudgeRotateDegrees;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_RightBracket))
   {
      turn = -(fine ? 1.0 : nudgeRotateDegrees);
   }
   if ((move.x == 0) && (move.y == 0) && (turn == 0))
   {
      return;
   }
   const Rig& rig = editor.rig();
   Pose pose = editor.pose();
   editor.beginEdit("nudge " + rig.bones[bone].name);
   if (turn != 0)
   {
      pose.bones[bone].rotation += turn;
   }
   else
   {
      const WorldPose world = solveWorld(rig, pose);
      moveBoneTo(rig, pose, bone, world.origin(bone) + move);
   }
   editor.applyPose(pose, {bone});
}
