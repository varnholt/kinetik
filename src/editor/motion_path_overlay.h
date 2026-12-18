#pragma once

#include <optional>
#include <vector>

#include <imgui.h>

#include "core/animation.h"
#include "editor/hitbox_overlay.h"

class Editor;

// The motion path on the stage: the arc the selected bone's tip travels, a dot per frame (keys
// bigger, earlier frames warm, later ones cool, fainter with distance), so wide gaps show fast
// motion. Drag a dot to move the pose of that frame (an in-between becomes a key); Alt-drag from
// one dot to another to even out the spacing between them.
class MotionPathOverlay
{
public:
   void draw(Editor& editor, ImDrawList* draw, const StageMapping& stage);

   // Handles the mouse on a dot of the path (or while dragging one); returns true then, so the
   // stage does not pose or pan at the same time.
   bool handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered);

private:
   struct Drag
   {
      int frame = -1;
      bool isEvening = false;  // Alt: evens out the spacing up to the dot it is released on
      Vec2 swayOffset;         // what sway adds to the point on that frame
      Animation startAnimation;
   };

   bool isShown(Editor& editor) const;
   std::vector<Vec2> trail(Editor& editor) const;
   int dotUnderMouse(Editor& editor, const StageMapping& stage) const;
   void startDrag(Editor& editor, int frame);
   void continueDrag(Editor& editor, const StageMapping& stage);
   void finishEvening(Editor& editor, int lastFrame);

   std::optional<Drag> _drag;
   int _hoverFrame = -1;
};
