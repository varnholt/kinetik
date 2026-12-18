// The editor's commands and importers, checked without opening a window.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "editor/editor.h"

namespace
{
Command commandOn(const std::string& name, ImGuiKeyChord chord, CommandContext context, const std::string& goesBefore = {})
{
   Command command;
   command.name = name;
   command.chord = chord;
   command.context = context;
   command.goesBefore = goesBefore;
   return command;
}

void testShortcutClashRules(const Check& check)
{
   const auto clashes = [](std::vector<Command> commands) { return findShortcutClashes(commands).size(); };
   check(
      clashes({commandOn("a", ImGuiKey_H, CommandContext::Everywhere), commandOn("b", ImGuiKey_H, CommandContext::RigMode)}) == 1,
      "a shortcut used everywhere and in Rig mode clashes"
   );
   check(
      clashes({commandOn("a", ImGuiKey_H, CommandContext::Animating), commandOn("b", ImGuiKey_H, CommandContext::RigMode)}) == 0,
      "Rig mode and animating may share a shortcut"
   );
   check(
      clashes({commandOn("a", ImGuiKey_C, CommandContext::Animating, "b"), commandOn("b", ImGuiKey_C, CommandContext::Everywhere)}) == 0,
      "a command may deliberately go before another on the same shortcut"
   );
   check(
      clashes({commandOn("b", ImGuiKey_C, CommandContext::Everywhere), commandOn("a", ImGuiKey_C, CommandContext::Animating, "b")}) == 1,
      "going before another command only works when added first"
   );
}

void testEditorShortcuts(const Check& check, const Editor& editor)
{
   const auto clashes = findShortcutClashes(editor.commands());
   for (const auto& [first, second] : clashes)
   {
      std::printf("  %s and %s share %s\n", first->name.c_str(), second->name.c_str(), first->shortcutLabel.c_str());
   }
   check(clashes.empty(), "no two editor commands share a shortcut where both could run");
}

void testImporters(const Check& check, Editor& editor)
{
   const ImporterRegistry& importers = editor.importers();
   const Importer* layers = importers.forFile("hero.PSD", false);
   check((layers != nullptr) && layers->reads("hero.aseprite"), "Photoshop and Aseprite files find the layer importer");
   check(importers.forFile("walk.mp4", false) == nullptr, "a video needs an open project");
   check(importers.forFile("walk.mp4", true) != nullptr, "a video opens Motion from video in a project");
   check(importers.forFile("arm.png", true) == nullptr, "images come in together when dropped, not one by one");

   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "importers";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   for (const char* name : {"parts/b.png", "parts/a.PNG", "parts/notes.txt", "head.png"})
   {
      std::ofstream(folder / name) << "x";
   }
   const auto files = filesOfKinds({folder / "parts", folder / "head.png", folder / "readme.md"}, partImageKinds());
   check(
      (files.size() == 3) && (files[0].filename() == "a.PNG") && (files[1].filename() == "b.png") && (files[2].filename() == "head.png"),
      "a folder stands for its images in name order"
   );
}

void testCopyAnimationsCommand(const Check& check, const Editor& editor)
{
   const Command* command = editor.findCommand("Copy animations from another character...");
   check(command != nullptr, "copying animations from another character is a command");
   check((command != nullptr) && !command->isEnabled(), "copying animations needs an open project");
}
}  // namespace

void testEditor(const Check& check)
{
   testShortcutClashRules(check);
   Editor editor;
   testEditorShortcuts(check, editor);
   testImporters(check, editor);
   testCopyAnimationsCommand(check, editor);
}
