#pragma once

#include <imgui.h>

#include "core/mesh.h"
#include "editor/hitbox_overlay.h"

class Editor;

// The push tool's points on the stage while animating: every bending part's and path's points,
// to drag. Dragging one pushes it on the frame shown and keys that, like posing.
class DeformOverlay
{
public:
   void draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const;

   // Handles the mouse when it is on one of those points (or dragging one); returns true then,
   // so the stage does not pose at the same time.
   bool handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered);

private:
   struct Grab
   {
      int slot = -1;
      DeformTarget target;
      int point = -1;
   };

   Grab pointUnderMouse(Editor& editor, const StageMapping& stage) const;
   void dragPoint(Editor& editor, const StageMapping& stage);

   Grab _drag;
};
