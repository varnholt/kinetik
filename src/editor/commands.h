#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

// Where a command works. Rig mode (building the character) and animating (posing and keying)
// never hold at the same time, so their commands may share a shortcut.
enum class CommandContext
{
   Everywhere,
   RigMode,
   Animating
};

// An action of the editor: it shows up in the command palette, can sit in a menu and may have a
// shortcut. It runs only in its context and while isEnabled says so.
struct Command
{
   std::string name;
   std::string shortcutLabel;
   ImGuiKeyChord chord = 0;
   std::function<void()> run;
   std::function<bool()> isEnabled;
   CommandContext context = CommandContext::Everywhere;
   // A command on the same shortcut that this one deliberately goes before while it is enabled,
   // like copying the picked keys before copying the pose; it must be added first.
   std::string goesBefore;
   // A second key for the same action, like Ctrl+Shift+Z next to Ctrl+Y for Redo.
   ImGuiKeyChord secondChord = 0;

   // True when this key runs the command.
   bool hasShortcut(ImGuiKeyChord key) const
   {
      return (key != 0) && ((key == chord) || (key == secondChord));
   }
};

// True when commands of these contexts can be run at the same time.
bool canOverlap(CommandContext a, CommandContext b);

// The commands that share a shortcut where both could run, and neither deliberately goes before
// the other: pressing the key would do one of them by surprise.
std::vector<std::pair<const Command*, const Command*>> findShortcutClashes(const std::vector<Command>& commands);
