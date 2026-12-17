#pragma once

class Editor;

// The selected bone's transform, attachment swaps per slot, and IK bend directions and mix.
class PropertiesPanel
{
public:
   static constexpr const char* windowName = "Properties";

   void draw(Editor& editor);

private:
   void drawBone(Editor& editor);
   void drawAttachments(Editor& editor);
   void drawIk(Editor& editor);

   bool _editing = false;  // a drag on a bone value has recorded its undo step
};
