#pragma once

#include <span>
#include <string>

#include <imgui.h>

// Small building blocks that give every panel the same look and behaviour.
namespace ui
{
// A tooltip for the last item: the name, and the shortcut drawn as a key cap.
void tooltip(const char* text, const char* shortcut = nullptr);

// A shortcut drawn as a small key cap at the cursor.
void keycap(const char* shortcut);
float keycapWidth(const char* shortcut);

// A square, frameless icon button. Disabled buttons are drawn dim and never return true.
bool iconButton(const char* icon, const char* tip, const char* shortcut = nullptr, bool enabled = true);

// An icon button that stays highlighted while `active` is set.
bool toggleButton(const char* icon, bool active, const char* tip, const char* shortcut = nullptr);

// The main action of a dialog or bar, in the accent colour.
bool primaryButton(const char* label, ImVec2 size = {0, 0});

struct Segment
{
   const char* label;
   const char* tip = nullptr;
   const char* shortcut = nullptr;
};

// A row of joined buttons of which one is selected. Returns true when the selection changed.
bool segmented(const char* id, int* selected, std::span<const Segment> segments);
float segmentedWidth(std::span<const Segment> segments);

// A thin vertical line between groups of items on one row.
void verticalSeparator();

// Whether a dialog, menu or other popup is open. Focusing a window closes them, so code that
// brings a panel to the front waits while this is true.
bool isPopupOpen();

// Scrolls the list being drawn just far enough to show the item drawn last. Only the list
// scrolls: the panel around it stays where the artist left it.
void scrollIntoView();

// A diamond before a keyable value: bright when the current frame holds its key, faint when the
// value comes from the keys around it. Followed by SameLine.
void keyMarker(bool isKeyed);

// A collapsible section header in the panel's bold font. Returns true while it is open.
bool section(const char* label, bool defaultOpen = true);

// Two-column property grid: labels on the left, full-width fields on the right.
bool beginProperties(const char* id, float labelWidth = 0);
void property(const char* label, const char* help = nullptr);
void endProperties();

// A centred hint for a panel that has nothing to show yet.
void emptyState(const char* icon, const char* title, const char* hint = nullptr);

// Text of the panel's dim colour, wrapped to the panel width.
void hint(const char* text);

// One line of text cut to maxWidth with "...", the whole text in a tooltip when it was cut.
void textEllipsis(const char* text, float maxWidth);

// A bold line of text over a group of settings.
void heading(const char* text);

// A one-line text field editing a std::string (up to 511 bytes).
void inputText(const char* id, std::string& value);

// The scrolling middle of a dialog: as tall as its content, but never so tall that the dialog,
// with footerHeight left below the middle for its buttons, leaves the main window.
void beginDialogBody(const char* id, float footerHeight);
void endDialogBody();

// Moves the current dialog up when it grew past the bottom of the main window after opening.
void keepDialogInWindow();
}  // namespace ui
