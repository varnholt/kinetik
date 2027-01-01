#pragma once

#include <span>

#include <imgui.h>

#include "core/affine.h"
#include "core/rasterizer.h"
#include "editor/deform_overlay.h"
#include "editor/hitbox_overlay.h"
#include "editor/mask_overlay.h"
#include "editor/motion_path_overlay.h"
#include "editor/panel.h"
#include "editor/path_overlay.h"
#include "editor/rig_stage.h"

class Editor;

// The large character: posing with the mouse, onion skins, reference ghost and overlays.
class ViewportPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Centre;
   }

   static constexpr const char* windowName = "Stage";

   // The commands of the stage's right-click menu, in Rig mode or while animating; nullptr
   // stands for a separator.
   static std::span<const char* const> stageMenuCommands(bool isRigMode);

   void draw(Editor& editor) override;

   // Zooms so the whole sprite cell fits, centred; in Rig mode also every part.
   void requestFit()
   {
      _fitRequested = true;
   }

   // Where parts added now should go (rig space): under the mouse, or the middle of the stage.
   Vec2 partDropPoint() const;

private:
   static constexpr int noAnimation = -2;  // matches no animation index; -1 is the setup pose

   enum class DragKind
   {
      None,
      Rotate,
      Move,
      MoveIkTarget,
      Chain,
      Pan
   };

   struct Drag
   {
      DragKind kind = DragKind::None;
      int bone = -1;
      int target = -1;
      Vec2 startMouse;
      Vec2 startOrigin;
      double startRotation = 0;
      double startAngle = 0;
   };

   void fitWhenNeeded(Editor& editor, ImVec2 available, ImVec2 size);
   void drawCanvas(Editor& editor, ImDrawList* draw, ImVec2 size);
   void drawOnionSkins(Editor& editor, ImDrawList* draw, ImVec2 canvasMax);
   void drawReferenceGhost(Editor& editor, ImDrawList* draw);
   void drawPixelGrid(Editor& editor, ImDrawList* draw, ImVec2 canvasMax);
   void beginOverlayBox(const char* id);
   void endOverlayBox();
   void drawViewToggles(Editor& editor, ImVec2 areaMin);
   void drawOnionSettings(Editor& editor);
   void drawZoomControls(ImVec2 areaMax);
   void drawStateBadge(Editor& editor, ImVec2 areaMin, ImVec2 areaMax);
   void drawOverlays(Editor& editor, ImDrawList* draw);
   void drawBones(Editor& editor, ImDrawList* draw);
   void drawBendButton(Editor& editor);
   void handleMouse(Editor& editor);
   void zoomWithWheel();
   bool panWithMouse();
   void openStageMenu(Editor& editor);
   void drawStageMenu(Editor& editor);
   void updateHoveredBone(Editor& editor);
   void startDrag(Editor& editor);
   void continueDrag(Editor& editor);
   void handleNudges(Editor& editor);
   int boneUnderMouse(Editor& editor) const;
   // The canvas area a fit shows (canvas pixels): the sprite cell, and in Rig mode every part.
   CanvasBounds fitBox(Editor& editor, ImVec2 size) const;
   ImVec2 toScreen(Vec2 rigPoint) const;
   Vec2 toRig(ImVec2 screen) const;
   StageMapping stageMapping() const;
   StageView stageView() const;

   float _zoom = 1;
   bool _fitRequested = true;
   bool _userZoomed = false;
   ImVec2 _fittedArea{0, 0};
   ImVec2 _fittedSize{0, 0};
   int _fittedAnimation = noAnimation;
   bool _canvasHovered = false;
   ImVec2 _pan{0, 0};
   ImVec2 _canvasOrigin{0, 0};
   Affine _view;
   Drag _drag;
   int _hoverBone = -1;
   HitboxOverlay _hitboxes;
   MaskOverlay _masks;
   DeformOverlay _deforms;
   MotionPathOverlay _motionPath;
   PathOverlay _paths;
   ImVec2 _areaCentre{0, 0};
   RigStage _rigStage;
};
