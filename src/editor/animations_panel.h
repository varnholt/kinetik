#pragma once

#include <optional>

#include "editor/panel.h"

class Editor;
struct Animation;

// The animation list (with rename, duplicate, reverse and delete) and the selected
// animation's settings: name, length, frame rate, playback, facing and sprite cell.
class AnimationsPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Left;
   }

   static constexpr const char* windowName = "Animations";

   void draw(Editor& editor) override;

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
   int _scrolledTo = -2;  // the animation the list last scrolled to; -1 is the setup pose
};
