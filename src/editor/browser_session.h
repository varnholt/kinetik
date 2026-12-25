#pragma once

class Editor;

// The browser page's work between visits. A page cannot write to the user's disk, so the open
// project is saved into the page's work folder while the artist works (once editing pauses), and
// that folder is kept in the browser's storage (browser_files.h). The next visit opens the
// project again and says so. Save still downloads a copy, which is what reaches the user's disk.
namespace browser_session
{
// Opens the project that was open at the end of the last visit, and says when the browser could
// not keep files at all.
void restore(Editor& editor);

// Adds "Forget the work kept in this browser" to the File menu and the command palette.
void addCommands(Editor& editor);

// Saves changes once editing has paused and remembers which project is open; once per frame.
void update(Editor& editor);
}  // namespace browser_session
