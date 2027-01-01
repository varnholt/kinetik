#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Kinds of file the editor asks for.
enum class FileChoice
{
   ProjectOrDrawing,  // a project, a Spine skeleton, or a layered drawing
   LayeredDrawing,    // a Photoshop or Aseprite file
   PartImages,        // PNG images to add as parts
   Skeleton,          // where to save a new character's Spine skeleton
   CopyFolder,        // a new folder for a copy of an example
   Video,             // a film of a move, for motion from video
   Sound,             // the sound of an event
   CharacterPicture   // a picture or layered drawing of a character, to auto-rig
};

// False where the editor asks for a path itself, in a popup.
bool hasNativeFileDialog();

// Asks for a file with the system's open dialog, or the browser's file picker, and hands the file
// to `opened`; nothing happens when cancelled. The system's dialog answers at once; a browser page
// gets its files a few frames later, uploaded into the page's own files.
void askForFileToOpen(FileChoice choice, std::function<void(const std::filesystem::path&)> opened);

// Asks for one or more files, like askForFileToOpen.
void askForFilesToOpen(FileChoice choice, std::function<void(const std::vector<std::filesystem::path>&)> opened);

// Asks where to save a file, suggesting `suggestedName`; empty when cancelled. A browser page
// answers at once with a new folder in its own files, whose files the browser downloads once they
// are written (see browser_files.h).
std::optional<std::filesystem::path> askForFileToSave(FileChoice choice, const std::wstring& suggestedName);

// False where the system has no way to show a folder in its file manager.
bool canShowFolder();

// Opens the folder in the system's file manager.
void showFolder(const std::filesystem::path& folder);
