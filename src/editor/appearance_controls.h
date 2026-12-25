#pragma once

class Editor;

// The appearance choices, in View > Appearance and in the preferences. Each change is kept at once.
namespace appearance_controls
{
// The items of the View > Appearance submenu.
void drawMenu(Editor& editor);

// The rows of the Appearance section in the preferences.
void drawSettings(Editor& editor);

// The editor's commands for the theme and the text size, for the command palette and agents.
void addCommands(Editor& editor);
}  // namespace appearance_controls
