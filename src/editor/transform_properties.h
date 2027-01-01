#pragma once

#include <imgui.h>

#include "core/rig.h"

class Editor;

// The Properties panel's section for transform constraints: the selected bone copying another
// bone's rotation, position, scale and shear. Rig mode starts and stops the copying and sets how
// it copies; the mixes can be keyed while animating.
class TransformProperties
{
public:
   void draw(Editor& editor);

private:
   void drawStart(Editor& editor);
   void drawMixes(Editor& editor, int constraint);
   void drawMappings(const TransformConstraintData& data);
   void drawSettings(Editor& editor, int constraint);

   // A percent slider that reports its value once the drag ends: one drag, one undo step, one key.
   bool percentOnRelease(const char* id, double& value);

   bool _isDragging = false;  // an offset drag has recorded its undo step
   ImGuiID _draggedSlider = 0;
   float _draggedValue = 0;
};
