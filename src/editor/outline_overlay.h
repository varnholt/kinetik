#pragma once

#include <functional>
#include <string>
#include <vector>

#include <imgui.h>

#include "core/affine.h"
#include "core/placed_outline.h"

class Editor;

// How the stage maps rig space to the screen and back.
struct StageMapping
{
   std::function<ImVec2(Vec2)> toScreen;
   std::function<Vec2(ImVec2)> toRig;
};

// Polygons on the stage whose corners the artist drags (hitboxes, masks): every one shown on this
// frame as an outline, and the selected bone's with corners. Double-click an edge for a new corner,
// right-click a corner to remove it. What the polygons are and how they change is the subclass's.
class OutlineOverlay
{
public:
   virtual ~OutlineOverlay() = default;

   void draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const;

   // Handles the mouse when it is on a corner or edge of an outline of the selected bone (or
   // dragging one); returns true then, so the stage does not pose or pan at the same time.
   bool handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered);

protected:
   struct Look
   {
      ImVec4 line;
      ImVec4 corner;
      float fillShare = 0;  // the fill's opacity, of the outline's
   };

   virtual bool isVisible(Editor& editor) const = 0;
   virtual Look look() const = 0;
   virtual const char* noun() const = 0;  // "hitbox", for undo steps and messages
   virtual std::vector<PlacedOutline> shownOutlines(Editor& editor) const = 0;
   // Changes of `outline`, one that is shown, to a place in rig space. The undo step is recorded.
   virtual void moveCorner(Editor& editor, const PlacedOutline& outline, int corner, Vec2 to) = 0;
   virtual void insertCorner(Editor& editor, const PlacedOutline& outline, int cornerBefore, Vec2 at) = 0;
   virtual void removeCorner(Editor& editor, const PlacedOutline& outline, int corner) = 0;

private:
   struct Grab
   {
      PlacedOutline outline;
      int corner = -1;  // the corner, or the edge from this corner to the next; -1: nothing
   };

   Grab cornerUnderMouse(Editor& editor, const StageMapping& stage) const;
   Grab edgeUnderMouse(Editor& editor, const StageMapping& stage) const;
   void dragCorner(Editor& editor, const StageMapping& stage);

   Grab _drag;
};
