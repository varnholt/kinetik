#pragma once

#include <string>

class Editor;

// Rig mode's panel: add images, the picked part's name, parent, hand or foot switch and delete,
// the parts in draw order (drag to reorder) and the skeleton (drag a bone onto another to
// attach it).
class RigPanel
{
public:
   static constexpr const char* windowName = "Rig";

   void draw(Editor& editor);

   // Brings the panel to the front, e.g. when Rig mode starts.
   void requestFocus()
   {
      _isFocusRequested = true;
   }

   // Puts the cursor in the picked part's name field.
   void startRename()
   {
      _isRenameRequested = true;
   }

private:
   void drawIntro(Editor& editor);
   void drawActions(Editor& editor);
   void drawPartList(Editor& editor);
   void drawPartRow(Editor& editor, int slot);
   void drawSkeleton(Editor& editor);
   void drawBoneNode(Editor& editor, int bone);
   void drawSelection(Editor& editor);
   void drawNameField(Editor& editor, int bone);
   void drawParentChoice(Editor& editor, int bone);
   void drawLimbSwitch(Editor& editor, int bone);
   void attach(Editor& editor, int bone, int parent);

   bool _isFocusRequested = false;
   bool _isRenameRequested = false;
   std::string _name;
   std::string _nameOf;  // the bone `_name` was filled from, so a new pick refills it
};
