#pragma once

#include <span>

// The pages of the documentation the editor links to. They open in the web browser.
struct HelpPage
{
   const char* command;  // its name in the Help menu and the command palette
   const char* url;
};

namespace help_pages
{
inline constexpr HelpPage firstAnimation{"Your first animation", "https://github.com/varnholt/kinetik/blob/main/docs/first-animation.md"};
inline constexpr HelpPage rigging{"Rig a character step by step", "https://github.com/varnholt/kinetik/blob/main/docs/rig-a-character.md"};
inline constexpr HelpPage walking{"Make your character walk", "https://github.com/varnholt/kinetik/blob/main/docs/walk.md"};
inline constexpr HelpPage swaying{"Hair and cloth that sway", "https://github.com/varnholt/kinetik/blob/main/docs/follow-through.md"};
inline constexpr HelpPage exporting{"Exporting", "https://github.com/varnholt/kinetik/blob/main/docs/exporting.md"};
inline constexpr HelpPage all{"All tutorials and help pages", "https://github.com/varnholt/kinetik#start-here"};
inline constexpr HelpPage problem{"Report a problem", "https://github.com/varnholt/kinetik/issues/new"};

// The tutorials, in the order of the Help menu.
std::span<const HelpPage> tutorials();

void open(const HelpPage& page);
}  // namespace help_pages
