#pragma once

#include <optional>

class Editor;
struct Animation;

// The animation list (with rename, duplicate, reverse and delete) and the selected
// animation's settings: name, length, frame rate, playback, facing and sprite cell.
class AnimationsPanel
{
public:
   static constexpr const char* windowName = "Animations";

   void draw(Editor& editor);

   // Shows a name field in place of the animation's row.
   void startRename(int index);

private:
   void drawHeader(Editor& editor);
   void drawList(Editor& editor);
   void drawRow(Editor& editor, int index);
   void drawRenameField(Editor& editor, int index);
   void drawContextMenu(Editor& editor);
   void drawSettings(Editor& editor, Animation& animation);
   void drawCellSettings(Editor& editor, Animation& animation);

   std::optional<int> _renaming;  // the animation whose name is being edited
   bool _renameFocus = false;
   bool _contextMenuRequested = false;
   char _renameBuffer[128] = {};
};
