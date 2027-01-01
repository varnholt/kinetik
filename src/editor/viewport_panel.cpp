#include "editor/viewport_panel.h"

#include <array>
#include <cmath>
#include <span>

#include <string>

#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

#include "editor/act_out_panel.h"
#include "editor/editor.h"
#include "editor/ik_bend_button.h"
#include "editor/main_menu.h"
#include "editor/pixel_panel.h"
#include "editor/sway_properties.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float handleRadius = 9.0f;
constexpr float boneHitDistance = 7.0f;
constexpr float minimumGridSpacing = 6.0f;
constexpr double rotateSnapDegrees = 5.0;
constexpr double nudgeRotateDegrees = 5.0;
constexpr int chainLength = 2;
constexpr int longChainLength = 3;
constexpr float gridAlpha = 0.086f;
constexpr float cellAlpha = 0.157f;
constexpr float overlayMargin = 10.0f;
constexpr float overlaySpacing = 2.0f;
constexpr float overlayPadding = 3.0f;
constexpr float overlayRounding = 6.0f;
constexpr float overlayBorders = 2.0f;  // one unscaled pixel on each side
constexpr float zoomLabelWidth = 56.0f;
constexpr float boneWidth = 2.0f;
constexpr float selectedBoneWidth = 3.0f;
constexpr float boneJointRadius = 3.5f;
constexpr float ikHandleWidth = 2.5f;
constexpr float ikHandleDotRadius = 3.0f;
constexpr float rootCrossHalfSize = 8.0f;  // bones without length are drawn as a cross
constexpr float fitMargin = 0.92f;
constexpr float minimumZoom = 0.05f;
constexpr float maximumZoom = 40.0f;
constexpr float wheelZoomStep = 1.15f;
constexpr int maxOnionFrames = 4;
constexpr const char* stageMenuId = "stage menu";

// The right-click menus of the stage, by command name; nullptr draws a separator.
constexpr std::array poseStageMenuCommands{
   "Key the full pose on this frame",
   "Copy pose",
   "Paste pose (keys it)",
   "Mirror pose (swap front and back limbs)",
   static_cast<const char*>(nullptr),
   "Flip the bend of the selected arm or leg",
   swayCommand::add,
   swayCommand::remove,
   "Add a hitbox to the selected bone",
};
constexpr std::array rigStageMenuCommands{
   "Rename the selected part or bone",
   "Hand or foot: set up IK for the selected part",
   static_cast<const char*>(nullptr),
   "Bring the selected part forward",
   "Send the selected part backward",
   static_cast<const char*>(nullptr),
   "Make the selected part bend (mesh and weights)",
   "Make the selected part a plain picture again",
   "Follow path: the tail or rope from the selected bone follows a path",
   "End path chain: the bones below the selected bone stop following the path",
   static_cast<const char*>(nullptr),
   "Delete the selected part or bone",
};

ImU32 overlayBackground32()
{
   return ImGui::ColorConvertFloat4ToU32(theme::colors().floatingBackground);
}

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
   const ImVec2 ab{b.x - a.x, b.y - a.y};
   const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
   const float t = (lengthSquared > 0) ? std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lengthSquared, 0.0f, 1.0f) : 0.0f;
   const float dx = a.x + ab.x * t - p.x;
   const float dy = a.y + ab.y * t - p.y;
   return std::sqrt(dx * dx + dy * dy);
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

StageMapping ViewportPanel::stageMapping() const
{
   return {[this](Vec2 p) { return toScreen(p); }, [this](ImVec2 p) { return toRig(p); }};
}

StageView ViewportPanel::stageView() const
{
   return {_view, _canvasOrigin, _zoom};
}

Vec2 ViewportPanel::partDropPoint() const
{
   return toRig(_canvasHovered ? ImGui::GetMousePos() : _areaCentre);
}

void ViewportPanel::draw(Editor& editor)
{
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().stageBackground);
   ImGui::Begin(windowName, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar();

   _view = editor.project().canvasView(editor.cell());
   const ImVec2 size = editor.largeArtSize();
   const ImVec2 available = ImGui::GetContentRegionAvail();
   fitWhenNeeded(editor, available, size);

   const ImVec2 areaMin = ImGui::GetCursorScreenPos();
   const ImVec2 areaMax{areaMin.x + available.x, areaMin.y + available.y};
   ImGui::SetNextItemAllowOverlap();
   ImGui::InvisibleButton(
      "canvas",
      {std::max(available.x, 1.0f), std::max(available.y, 1.0f)},
      ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle
   );
   _canvasHovered = ImGui::IsItemHovered();
   _areaCentre = {areaMin.x + (available.x * 0.5f), areaMin.y + (available.y * 0.5f)};
   if (_canvasHovered)
   {
      zoomWithWheel();
   }
   _canvasOrigin = {areaMin.x + (available.x - size.x * _zoom) * 0.5f + _pan.x, areaMin.y + (available.y - size.y * _zoom) * 0.5f + _pan.y};

   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(areaMin, areaMax, true);
   drawCanvas(editor, draw, size);
   drawOverlays(editor, draw);
   draw->PopClipRect();
   drawBendButton(editor);

   handleMouse(editor);
   drawStageMenu(editor);
   handleNudges(editor);

   drawViewToggles(editor, areaMin);
   drawZoomControls(areaMax);
   drawStateBadge(editor, areaMin, areaMax);
   ImGui::End();
}

void ViewportPanel::fitWhenNeeded(Editor& editor, ImVec2 available, ImVec2 size)
{
   // Fits on open, on a new animation or cell size, and when the panel is resized, unless the
   // user has zoomed or panned by hand since.
   const bool animationChanged = editor.animationIndex() != _fittedAnimation;
   const bool sizeChanged = (size.x != _fittedSize.x) || (size.y != _fittedSize.y);
   const bool areaChanged = (available.x != _fittedArea.x) || (available.y != _fittedArea.y);
   if (!_fitRequested && !animationChanged && !sizeChanged && (!areaChanged || _userZoomed))
   {
      return;
   }
   if ((available.x < 1) || (available.y < 1) || (size.x < 1) || (size.y < 1))
   {
      return;
   }
   const CanvasBounds box = fitBox(editor, size);
   const float boxWidth = static_cast<float>(box.maxX - box.minX);
   const float boxHeight = static_cast<float>(box.maxY - box.minY);
   _zoom = std::max(minimumZoom, std::min(available.x / boxWidth, available.y / boxHeight) * fitMargin);
   // The canvas is drawn centred; the pan moves the box's middle to the middle of the area.
   _pan = {
      (size.x * 0.5f - static_cast<float>(box.minX + box.maxX) * 0.5f) * _zoom,
      (size.y * 0.5f - static_cast<float>(box.minY + box.maxY) * 0.5f) * _zoom
   };
   _fitRequested = false;
   _userZoomed = false;
   _fittedArea = available;
   _fittedSize = size;
   _fittedAnimation = editor.animationIndex();
}

CanvasBounds ViewportPanel::fitBox(Editor& editor, ImVec2 size) const
{
   const CanvasBounds cell{0, 0, size.x, size.y};
   // Rig mode draws the parts also where they reach past the sprite cell, and parts that were
   // just added are often laid out beyond it.
   if (!editor.isRigMode())
   {
      return cell;
   }
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const auto images = [&editor](const std::string& name) { return editor.project().image(name); };
   const RenderOptions options{.view = _view, .skin = editor.shownSkin()};
   const std::optional<CanvasBounds> parts = drawnBounds(rig, pose, solveWorld(rig, pose, editor.shownSkin()), images, options);
   return parts ? united(cell, *parts) : cell;
}

void ViewportPanel::drawCanvas(Editor& editor, ImDrawList* draw, ImVec2 size)
{
   const ImVec2 canvasMax{_canvasOrigin.x + size.x * _zoom, _canvasOrigin.y + size.y * _zoom};
   draw->AddRectFilled(_canvasOrigin, canvasMax, theme::color(theme::colors().canvasBackground));
   if (editor.view.onion.enabled && (editor.animation() != nullptr))
   {
      drawOnionSkins(editor, draw, canvasMax);
   }
   // Rig mode draws the parts itself, also where they reach past the sprite cell.
   if (!editor.isRigMode())
   {
      draw->AddImage(editor.currentFrame().largeTexture.id(), _canvasOrigin, canvasMax);
   }
   if (editor.view.showReferenceGhost)
   {
      drawReferenceGhost(editor, draw);
   }
   if (editor.view.showPixelGrid)
   {
      drawPixelGrid(editor, draw, canvasMax);
   }
   if (editor.view.showCell)
   {
      draw->AddRect(_canvasOrigin, canvasMax, theme::color(theme::colors().contrast, cellAlpha));
   }
}

// Earlier frames tinted red, later frames green, fainter with distance.
void ViewportPanel::drawOnionSkins(Editor& editor, ImDrawList* draw, ImVec2 canvasMax)
{
   const int count = editor.animation()->frameCount;
   const float opacity = editor.view.onion.opacity;
   for (int distance = editor.view.onion.before; distance >= 1; --distance)
   {
      if (RenderedFrame* earlier = editor.cachedFrame(wrapFrame(editor.frame() - distance, count)))
      {
         draw->AddImage(
            earlier->largeTexture.id(),
            _canvasOrigin,
            canvasMax,
            {0, 0},
            {1, 1},
            theme::color(theme::colors().onionBefore, opacity / static_cast<float>(distance))
         );
      }
   }
   for (int distance = editor.view.onion.after; distance >= 1; --distance)
   {
      if (RenderedFrame* later = editor.cachedFrame(wrapFrame(editor.frame() + distance, count)))
      {
         draw->AddImage(
            later->largeTexture.id(),
            _canvasOrigin,
            canvasMax,
            {0, 0},
            {1, 1},
            theme::color(theme::colors().onionAfter, opacity / static_cast<float>(distance))
         );
      }
   }
}

// The reference frame, scaled up, with its origin on the character's root.
void ViewportPanel::drawReferenceGhost(Editor& editor, ImDrawList* draw)
{
   Texture* texture = editor.referenceTexture();
   if (texture == nullptr)
   {
      return;
   }
   const int scale = editor.project().settings.pixel.scale;
   const Vec2 offset = referenceOffsetInCell(*editor.referenceAnimation(), editor.cell().origin);
   const float x = static_cast<float>(offset.x) * scale;
   const float y = static_cast<float>(offset.y) * scale;
   const ImVec2 topLeft{_canvasOrigin.x + x * _zoom, _canvasOrigin.y + y * _zoom};
   const ImVec2 bottomRight{topLeft.x + texture->width() * scale * _zoom, topLeft.y + texture->height() * scale * _zoom};
   draw->AddImage(
      texture->id(), topLeft, bottomRight, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, static_cast<int>(editor.view.referenceOpacity * 255))
   );
}

// One cell per sprite pixel, left out when the cells would be too small to see.
void ViewportPanel::drawPixelGrid(Editor& editor, ImDrawList* draw, ImVec2 canvasMax)
{
   const float gridStep = editor.project().settings.pixel.scale * _zoom;
   if (gridStep < minimumGridSpacing)
   {
      return;
   }
   for (float x = _canvasOrigin.x; x <= canvasMax.x; x += gridStep)
   {
      draw->AddLine({x, _canvasOrigin.y}, {x, canvasMax.y}, theme::color(theme::colors().contrast, gridAlpha));
   }
   for (float y = _canvasOrigin.y; y <= canvasMax.y; y += gridStep)
   {
      draw->AddLine({_canvasOrigin.x, y}, {canvasMax.x, y}, theme::color(theme::colors().contrast, gridAlpha));
   }
}

// A small rounded box of buttons floating over the stage.
void ViewportPanel::beginOverlayBox(const char* id)
{
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(overlaySpacing), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::px(overlayRounding));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(overlayPadding), theme::px(overlayPadding)});
   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().floatingBackground);
   ImGui::BeginChild(
      id,
      {0, 0},
      ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders,
      ImGuiWindowFlags_NoScrollbar
   );
}

void ViewportPanel::endOverlayBox()
{
   ImGui::EndChild();
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
}

void ViewportPanel::drawViewToggles(Editor& editor, ImVec2 areaMin)
{
   ViewOptions& v = editor.view;
   const float margin = theme::px(overlayMargin);
   ImGui::SetCursorScreenPos({areaMin.x + margin, areaMin.y + margin});
   beginOverlayBox("view toggles");
   if (ui::toggleButton(ICON_FA_LAYER_GROUP, v.onion.enabled, "Onion skin: the frames before (red) and after (green)", "O"))
   {
      v.onion.enabled = !v.onion.enabled;
   }
   ImGui::SameLine();
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {theme::px(2), ImGui::GetStyle().FramePadding.y});
   ImGui::PushStyleColor(ImGuiCol_Button, theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   if (ImGui::Button(ICON_FA_CARET_DOWN, {theme::px(14), ImGui::GetFrameHeight()}))
   {
      ImGui::OpenPopup("onion settings");
   }
   ImGui::PopStyleColor(2);
   ImGui::PopStyleVar();
   ui::tooltip("Onion skin settings");
   drawOnionSettings(editor);
   // The ghost and the grid belong to pixel art, which the pixel preview stands for.
   if (editor.pixelPanel().isOpen())
   {
      ImGui::SameLine();
      if (ui::toggleButton(
             ICON_FA_GHOST,
             v.showReferenceGhost,
             "Reference ghost: the game's own frame behind the character (pick it in Pixel preview)",
             "F"
          ))
      {
         v.showReferenceGhost = !v.showReferenceGhost;
      }
      ImGui::SameLine();
      if (ui::toggleButton(ICON_FA_TABLE_CELLS, v.showPixelGrid, "Pixel grid: one cell per sprite pixel", "G"))
      {
         v.showPixelGrid = !v.showPixelGrid;
      }
   }
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_BONE, v.showBones, "Bones and IK handles", "B"))
   {
      v.showBones = !v.showBones;
   }
   ImGui::SameLine();
   if (ui::toggleButton(
          ICON_FA_ROUTE,
          v.showMotionPath,
          "Motion path: the arc of the selected bone over all frames. Drag a dot to move that pose, Alt-drag to even out the spacing",
          "P"
       ))
   {
      v.showMotionPath = !v.showMotionPath;
   }
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_VECTOR_SQUARE, v.showHitboxes, "Hitboxes: add one to the selected bone in Properties", "Shift+H"))
   {
      v.showHitboxes = !v.showHitboxes;
   }
   endOverlayBox();
}

void ViewportPanel::drawOnionSettings(Editor& editor)
{
   OnionSkin& onion = editor.view.onion;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(12), theme::px(10)});
   if (ImGui::BeginPopup("onion settings"))
   {
      ui::heading("Onion skin");
      ImGui::Checkbox("Show", &onion.enabled);
      if (ui::beginProperties("onion", 80))
      {
         ui::property("Before", "Earlier frames, drawn red");
         ImGui::SetNextItemWidth(theme::px(140));
         ImGui::SliderInt("##before", &onion.before, 0, maxOnionFrames);
         ui::property("After", "Later frames, drawn green");
         ImGui::SetNextItemWidth(theme::px(140));
         ImGui::SliderInt("##after", &onion.after, 0, maxOnionFrames);
         ui::property("Opacity");
         ImGui::SetNextItemWidth(theme::px(140));
         ImGui::SliderFloat("##opacity", &onion.opacity, 0.05f, 1.0f, "%.2f");
         ui::endProperties();
      }
      ImGui::EndPopup();
   }
   ImGui::PopStyleVar();
}

void ViewportPanel::drawZoomControls(ImVec2 areaMax)
{
   const float margin = theme::px(overlayMargin);
   const std::string label = std::to_string(static_cast<int>(std::round(_zoom * 100))) + " %";
   const float labelWidth = theme::px(zoomLabelWidth);
   // The box holds the label and the fit button, plus its padding and border on both sides.
   const float width = labelWidth + ImGui::GetFrameHeight() + theme::px(overlaySpacing) + theme::px(overlayPadding * 2) + overlayBorders;
   ImGui::SetCursorScreenPos(
      {areaMax.x - margin - width, areaMax.y - margin - ImGui::GetFrameHeight() - theme::px(overlayPadding * 2) - overlayBorders}
   );
   beginOverlayBox("zoom");
   ImGui::PushStyleColor(ImGuiCol_Button, theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   if (ImGui::Button(label.c_str(), {labelWidth, 0}))
   {
      requestFit();
   }
   ImGui::PopStyleColor(2);
   ui::tooltip("Zoom (mouse wheel). Pan with the middle or right mouse button. Click to fit.", "Z");
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_EXPAND, "Fit the character into the stage", "Z"))
   {
      requestFit();
   }
   endOverlayBox();
}

void ViewportPanel::drawStateBadge(Editor& editor, ImVec2 areaMin, ImVec2 areaMax)
{
   // Says what a drag on the stage will change, where the user is looking.
   const char* text = nullptr;
   ImVec4 color = theme::colors().textDim;
   if (editor.isRigMode())
   {
      text = ICON_FA_PERSON_RAYS "  Rig mode: build the character";
      color = theme::colors().accentHovered;
   }
   else if (editor.animation() == nullptr)
   {
      text = ICON_FA_PERSON "  Setup pose: changes move the rig itself";
      color = theme::colors().warning;
   }
   else if (editor.hasUnkeyedChanges())
   {
      text = ICON_FA_TRIANGLE_EXCLAMATION "  Unkeyed changes: press K to key them";
      color = theme::colors().warning;
   }
   else if (editor.isAutoKeyOn)
   {
      text = ICON_FA_CIRCLE "  Auto key";
      color = theme::colors().record;
   }
   if (text == nullptr)
   {
      return;
   }
   const float margin = theme::px(overlayMargin);
   const ImVec2 padding{theme::px(10), theme::px(5)};
   const ImVec2 size = ImGui::CalcTextSize(text);
   const ImVec2 min{areaMax.x - margin - size.x - padding.x * 2, areaMin.y + margin};
   const ImVec2 max{areaMax.x - margin, min.y + size.y + padding.y * 2};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(min, max, overlayBackground32(), theme::px(6));
   draw->AddRect(min, max, theme::color(color, 0.35f), theme::px(6));
   draw->AddText({min.x + padding.x, min.y + padding.y}, theme::color(color), text);
}

void ViewportPanel::drawOverlays(Editor& editor, ImDrawList* draw)
{
   if (editor.isRigMode())
   {
      _rigStage.draw(editor, stageView(), draw);
      _paths.draw(editor, draw, stageMapping());
      _masks.draw(editor, draw, stageMapping());
      return;
   }
   _paths.draw(editor, draw, stageMapping());
   _hitboxes.draw(editor, draw, stageMapping());
   _masks.draw(editor, draw, stageMapping());
   editor.actOutPanel().drawStageOverlay(draw, stageMapping());
   if (editor.view.showBones)
   {
      drawBones(editor, draw);
   }
   _deforms.draw(editor, draw, stageMapping());
   _motionPath.draw(editor, draw, stageMapping());
}

// Bones as lines from origin to tip, IK targets as rings, bones without length as crosses.
void ViewportPanel::drawBones(Editor& editor, ImDrawList* draw)
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.shownPose(), editor.shownSkin());
   const int selected = editor.selectedBone();
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const ImU32 color = (bone == selected)     ? theme::color(theme::colors().selection)
                          : (bone == _hoverBone) ? theme::color(theme::colors().hover)
                                                 : theme::color(theme::colors().bone);
      const ImVec2 origin = toScreen(world.origin(bone));
      if (rig.isIkTarget(bone))
      {
         draw->AddCircle(
            origin,
            handleRadius,
            (bone == selected) ? theme::color(theme::colors().selection) : theme::color(theme::colors().ikTarget),
            0,
            ikHandleWidth
         );
         draw->AddCircleFilled(origin, ikHandleDotRadius, theme::color(theme::colors().ikTarget));
         continue;
      }
      if (rig.bones[i].length <= 0)
      {
         draw->AddLine({origin.x - rootCrossHalfSize, origin.y}, {origin.x + rootCrossHalfSize, origin.y}, color, boneWidth);
         draw->AddLine({origin.x, origin.y - rootCrossHalfSize}, {origin.x, origin.y + rootCrossHalfSize}, color, boneWidth);
         continue;
      }
      const ImVec2 tip = toScreen(world.tip(bone, rig.bones[i].length));
      draw->AddLine(origin, tip, color, (bone == selected) ? selectedBoneWidth : boneWidth);
      draw->AddCircleFilled(origin, boneJointRadius, color);
   }
}

void ViewportPanel::drawBendButton(Editor& editor)
{
   if (editor.isRigMode() || !editor.view.showBones || !editor.canFlipSelectedBend() || (_drag.kind != DragKind::None))
   {
      return;
   }
   const Rig& rig = editor.rig();
   const int target = rig.ikConstraints[editor.selectedIkConstraint()].target;
   drawIkBendButton(editor, toScreen(solveWorld(rig, editor.pose(), editor.shownSkin()).origin(target)));
}

int ViewportPanel::boneUnderMouse(Editor& editor) const
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.shownPose(), editor.shownSkin());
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
   const bool isOverlayGrab =
      !editor.isRigMode() && (_drag.kind == DragKind::None) &&
      (_motionPath.handleMouse(editor, stageMapping(), _canvasHovered) || _deforms.handleMouse(editor, stageMapping(), _canvasHovered) ||
       _hitboxes.handleMouse(editor, stageMapping(), _canvasHovered));
   // Masks are part of the rig: Rig mode drags their corners too, unless another tool is in hand.
   const bool isMaskGrab = (_drag.kind == DragKind::None) && (!editor.isRigMode() || (editor.rigTool == RigTool::Arrange)) &&
                           !isOverlayGrab && _masks.handleMouse(editor, stageMapping(), _canvasHovered);
   if (isOverlayGrab || isMaskGrab)
   {
      _hoverBone = -1;
      return;
   }
   const bool isPanning = panWithMouse();
   // A right click that did not pan opens the menu of what is under the mouse.
   if (_canvasHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right))
   {
      openStageMenu(editor);
   }
   if (isPanning)
   {
      return;
   }
   if (editor.isRigMode())
   {
      if (!_paths.handleMouse(editor, stageMapping(), _canvasHovered))
      {
         _rigStage.handleMouse(editor, stageView(), _canvasHovered);
      }
      return;
   }
   if (_drag.kind == DragKind::None)
   {
      updateHoveredBone(editor);
   }
   if (_canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      editor.selectBone(_hoverBone);
      if (_hoverBone < 0)
      {
         return;
      }
      startDrag(editor);
   }
   continueDrag(editor);
}

// Zooms around the mouse, so the point under it stays in place.
void ViewportPanel::zoomWithWheel()
{
   const ImGuiIO& io = ImGui::GetIO();
   if (io.MouseWheel == 0)
   {
      return;
   }
   const float factor = std::pow(wheelZoomStep, io.MouseWheel);
   const ImVec2 mouse = io.MousePos;
   const float nextZoom = std::clamp(_zoom * factor, minimumZoom, maximumZoom);
   // Pan offsets the canvas centre, so scale the cursor's distance from that centre.
   const float correction = 1.0f - nextZoom / _zoom;
   _pan.x += (mouse.x - _areaCentre.x - _pan.x) * correction;
   _pan.y += (mouse.y - _areaCentre.y - _pan.y) * correction;
   _zoom = nextZoom;
   _userZoomed = true;
}

// Pans with the middle or right button held. Returns true while panning.
bool ViewportPanel::panWithMouse()
{
   if (_canvasHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
   {
      _drag.kind = DragKind::Pan;
   }
   if (_drag.kind != DragKind::Pan)
   {
      return false;
   }
   const ImGuiIO& io = ImGui::GetIO();
   _pan.x += io.MouseDelta.x;
   _pan.y += io.MouseDelta.y;
   _userZoomed = true;
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
   {
      _drag.kind = DragKind::None;
   }
   return true;
}

std::span<const char* const> ViewportPanel::stageMenuCommands(bool isRigMode)
{
   if (isRigMode)
   {
      return rigStageMenuCommands;
   }
   return poseStageMenuCommands;
}

// Picks the part or bone under the mouse and opens its menu; nothing under the mouse, no menu.
void ViewportPanel::openStageMenu(Editor& editor)
{
   if (editor.isRigMode())
   {
      if (!_rigStage.selectAt(editor, stageView(), ImGui::GetMousePos()))
      {
         return;
      }
   }
   else
   {
      const int bone = boneUnderMouse(editor);
      if (bone < 0)
      {
         return;
      }
      editor.selectBone(bone);
   }
   ImGui::OpenPopup(stageMenuId);
}

// The commands for the picked bone or part, as in the menus and the command palette.
void ViewportPanel::drawStageMenu(Editor& editor)
{
   if (!ImGui::BeginPopup(stageMenuId))
   {
      return;
   }
   const Rig& rig = editor.rig();
   const int part = editor.selectedPart();
   const int bone = editor.selectedBone();
   const bool isPart = editor.isRigMode() && (part >= 0);
   const std::string& name = isPart ? rig.slots[part].name : ((bone >= 0) ? rig.bones[bone].name : std::string());
   ImGui::TextDisabled("%s", name.c_str());
   ImGui::Separator();
   for (const char* command : stageMenuCommands(editor.isRigMode()))
   {
      if (command == nullptr)
      {
         ImGui::Separator();
         continue;
      }
      drawCommandMenuItem(editor, command);
   }
   ImGui::EndPopup();
}

void ViewportPanel::updateHoveredBone(Editor& editor)
{
   _hoverBone = _canvasHovered ? boneUnderMouse(editor) : -1;
   if (_hoverBone >= 0)
   {
      ImGui::SetTooltip("%s", editor.rig().bones[_hoverBone].name.c_str());
   }
}

// Starts a drag on the hovered bone. What the drag does depends on the tool and the bone:
// bend a chain, move the bone, move the IK target of its chain, or rotate it.
void ViewportPanel::startDrag(Editor& editor)
{
   const ImGuiIO& io = ImGui::GetIO();
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   _drag = {};
   _drag.bone = _hoverBone;
   _drag.startMouse = toRig(io.MousePos);
   _drag.startOrigin = world.origin(_hoverBone);
   _drag.startRotation = editor.pose().bones[_hoverBone].rotation;
   _drag.startAngle = directionDegrees(_drag.startMouse - _drag.startOrigin);
   const int ikConstraint = rig.ikConstraintContaining(_hoverBone);
   const bool isChainDrag = (editor.tool == PoseTool::Chain) || io.KeyAlt;
   const bool isRoot = rig.bones[_hoverBone].parent < 0;
   if (isChainDrag)
   {
      _drag.kind = DragKind::Chain;
   }
   else if ((editor.tool == PoseTool::Move) || rig.isIkTarget(_hoverBone) || isRoot || (rig.bones[_hoverBone].length <= 0))
   {
      _drag.kind = DragKind::Move;
   }
   else if (ikConstraint >= 0)
   {
      _drag.kind = DragKind::MoveIkTarget;
      _drag.target = rig.ikConstraints[ikConstraint].target;
      _drag.startOrigin = world.origin(_drag.target);
   }
   else
   {
      _drag.kind = DragKind::Rotate;
   }
   // a recording pass is one undo step of its own
   if (!editor.actOutPanel().isRecording())
   {
      editor.beginEdit("pose " + rig.bones[_hoverBone].name);
   }
}

// Applies the running drag to the pose while the left button is held and the mouse moves.
void ViewportPanel::continueDrag(Editor& editor)
{
   if (_drag.kind == DragKind::None)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag.kind = DragKind::None;
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   // while acting out, the animation moves under a still mouse, so the held pose counts each frame
   ActOutPanel& actOut = editor.actOutPanel();
   if (!actOut.isRecording() && (io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return;
   }

   const Rig& rig = editor.rig();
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
   if (actOut.isRecording())
   {
      actOut.capture(editor, pose, changed);
      return;
   }
   editor.applyPose(pose, changed);
}

void ViewportPanel::handleNudges(Editor& editor)
{
   if (editor.isRigMode())
   {
      _rigStage.handleNudges(editor);
      return;
   }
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
      const WorldPose world = solveWorld(rig, pose, editor.shownSkin());
      moveBoneTo(rig, pose, bone, world.origin(bone) + move);
   }
   editor.applyPose(pose, {bone});
}
