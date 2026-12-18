#pragma once

#include <string>
#include <vector>

#include <imgui.h>

#include "core/path_edits.h"
#include "editor/hitbox_overlay.h"

class Editor;

// Paths on the stage, drawn in the editor only: every path shown on this frame as its curve. In
// Rig mode their points and handles can be dragged, and the path tool draws new ones: click to
// place a point, drag to pull out its handles; click the first point to close the path, the
// last one (or Enter) to finish it, Escape to drop it.
class PathOverlay
{
public:
   void draw(Editor& editor, ImDrawList* draw, const StageMapping& stage) const;

   // Handles the mouse in Rig mode for the path tool and on path points and handles; returns true
   // when it used the mouse, so the stage does not pick or move parts at the same time.
   bool handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered);

private:
   struct DraftPoint
   {
      Vec2 point;
      Vec2 handleAfter;
      bool hasOwnHandles = false;  // pulled out by dragging; others are rounded automatically
   };

   struct Grab
   {
      int slot = -1;
      std::string path;
      int vertex = -1;
   };

   void drawPath(Editor& editor, ImDrawList* draw, const StageMapping& stage, int slot, const PathAttachment& path) const;
   void drawDraft(ImDrawList* draw, const StageMapping& stage) const;
   bool handleDrawing(Editor& editor, const StageMapping& stage, bool isCanvasHovered);
   bool handleVertexDrag(Editor& editor, const StageMapping& stage, bool isCanvasHovered);
   Grab vertexUnderMouse(Editor& editor, const StageMapping& stage) const;
   std::vector<PathPointPlacement> draftPlacements(bool isClosed) const;
   void finishDraft(Editor& editor, bool isClosed);

   std::vector<DraftPoint> _draft;
   bool _isPullingHandle = false;
   Grab _drag;
   bool _hasMoved = false;
};
