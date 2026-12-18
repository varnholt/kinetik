#pragma once

#include "core/paths.h"

class Editor;

// The Properties panel's section for paths: where each chain sits on its path, and for the
// selected chain how far apart its bones are, how strongly they follow and how they turn.
class PathProperties
{
public:
   void draw(Editor& editor);

private:
   void drawFollowButton(Editor& editor);
   void drawChainButtons(Editor& editor, int constraint);
   void drawPosition(Editor& editor, int constraint, PathValue value);
   void drawOptions(Editor& editor, int constraint, PathValue value);
   void drawModes(Editor& editor, int constraint);

   // Applies a slider's value while it is dragged; the first change records the undo step.
   void applyWhileDragged(Editor& editor, int constraint, const PathValue& value, bool isChanged);

   bool _isDragging = false;  // a slider drag has recorded its undo step
};
