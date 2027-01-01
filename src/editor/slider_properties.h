#pragma once

#include "core/rig.h"

class Editor;

// The Properties panel's section for sliders: animations that play on top of the others. Where each
// stands and how much of it shows can be keyed; Rig mode adds them and lets a bone drive them.
class SliderProperties
{
public:
   void draw(Editor& editor);

private:
   void drawStart(Editor& editor);
   void drawValue(Editor& editor, int slider);
   void drawSettings(Editor& editor, int slider);
   void drawRange(Editor& editor, int slider);

   int _draggedSlider = -1;    // its value is being dragged: one drag is one undo step
   bool _isRangeHeld = false;  // a range drag has recorded its undo step
};
