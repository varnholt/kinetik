#pragma once

#include <imgui.h>

#include "core/animation.h"
#include "editor/panel.h"
#include "editor/path_properties.h"
#include "editor/slider_properties.h"
#include "editor/slot_properties.h"
#include "editor/sway_properties.h"
#include "editor/transform_properties.h"

class Editor;

// The selected bone's transform and sway, attachment swaps per slot, the IK settings (bend and
// mix for every limb, the rarer Spine options for the selected one) and the paths chains follow.
class PropertiesPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::RightLower;
   }

   static constexpr const char* windowName = "Properties";

   void draw(Editor& editor) override;

private:
   void drawBone(Editor& editor);
   void drawInherit(Editor& editor, int bone);
   void drawAttachments(Editor& editor);
   void drawSequence(Editor& editor, int slot);
   bool drawMakeSequence(Editor& editor, int slot);
   void drawIk(Editor& editor);
   void drawIkOptions(Editor& editor, int constraint, IkValue value);

   // A slider that reports its value once the drag ends: one drag, one undo step, one key.
   bool sliderOnRelease(const char* id, double& value, float min, float max, const char* format);

   SlotProperties _slots;
   PathProperties _paths;
   SwayProperties _sway;
   TransformProperties _transforms;
   SliderProperties _sliders;
   bool _editing = false;  // a drag on a bone value has recorded its undo step
   ImGuiID _draggedSlider = 0;
   float _draggedValue = 0;
};
