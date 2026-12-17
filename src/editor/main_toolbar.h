#pragma once

class Editor;

// The slim bar under the menu: tools, undo and redo, keying, the skin shown, the command search
// and Export.
class MainToolbar
{
public:
   void draw(Editor& editor);

   // Height of the bar; the dock space starts below it.
   static float height();

private:
   void drawRigToggle(Editor& editor);
   void drawTools(Editor& editor);
   void drawRigTools(Editor& editor);
   void drawHistory(Editor& editor);
   void drawKeying(Editor& editor);
   void drawSkinSwitch(Editor& editor);
   void drawCommandSearch(Editor& editor, float width);
};
