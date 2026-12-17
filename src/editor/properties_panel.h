#pragma once

#include <imgui.h>

#include "core/animation.h"
#include "editor/slot_properties.h"

class Editor;

// The selected bone's transform, attachment swaps per slot, and the IK settings: bend and mix
// for every limb, the rarer Spine options for the selected one.
class PropertiesPanel
{
public:
   static constexpr const char* windowName = "Properties";

   void draw(Editor& editor);

private:
   void drawBone(Editor& editor);
   void drawAttachments(Editor& editor);
   void drawIk(Editor& editor);
   void drawIkOptions(Editor& editor, int constraint, IkValue value);

   // A slider that reports its value once the drag ends: one drag, one undo step, one key.
   bool sliderOnRelease(const char* id, double& value, float min, float max, const char* format);

   SlotProperties _slots;
   bool _editing = false;  // a drag on a bone value has recorded its undo step
   ImGuiID _draggedSlider = 0;
   float _draggedValue = 0;
};
