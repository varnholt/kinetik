#pragma once

#include <functional>
#include <string>

#include <imgui.h>

#include "core/affine.h"

class Editor;

// How the stage maps rig space to the screen and back.
struct StageMapping
{
   std::function<ImVec2(Vec2)> toScreen;
   std::function<Vec2(ImVec2)> toRig;
};

// Hitboxes on the stage: every hitbox shown on this frame as an outline, and the selected bone's
// with corners to drag. Double-click an edge for a new corner, right-click a corner to remove it.
class HitboxOverlay
{
public:
   void draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const;

   // Handles the mouse when it is on a hitbox corner or edge of the selected bone (or dragging
   // one); returns true then, so the stage does not pose or pan at the same time.
   bool handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered);

private:
   struct Grab
   {
      int slot = -1;
      std::string name;
      int corner = -1;  // the corner, or the edge from this corner to the next
   };

   Grab cornerUnderMouse(Editor& editor, const StageMapping& stage) const;
   Grab edgeUnderMouse(Editor& editor, const StageMapping& stage) const;
   void dragCorner(Editor& editor, const StageMapping& stage);
   void insertCorner(Editor& editor, const StageMapping& stage, const Grab& edge);
   void removeCorner(Editor& editor, const Grab& corner);

   Grab _drag;
};
