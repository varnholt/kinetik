#pragma once

#include <imgui.h>

#include "core/affine.h"

class Editor;

// The large puppet: posing with the mouse, onion skins, reference ghost and overlays.
class ViewportPanel
{
public:
   void draw(Editor& editor);

private:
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

   void drawToolbar(Editor& editor);
   void drawOverlays(Editor& editor, ImDrawList* draw);
   void handleMouse(Editor& editor);
   void handleNudges(Editor& editor);
   int boneUnderMouse(Editor& editor) const;
   ImVec2 toScreen(Vec2 rigPoint) const;
   Vec2 toRig(ImVec2 screen) const;

   float _zoom = 0;
   ImVec2 _pan{0, 0};
   ImVec2 _canvasOrigin{0, 0};
   Affine _view;
   Drag _drag;
   int _hoverBone = -1;
};
