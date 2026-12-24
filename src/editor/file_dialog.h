#pragma once

#include <filesystem>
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
   CharacterPicture   // a picture or layered drawing of a character, to auto-rig
};

// False where the editor asks for a path itself, in a popup.
bool hasNativeFileDialog();

// Asks for a file with the system's open dialog; empty when cancelled.
std::optional<std::filesystem::path> askForFileToOpen(FileChoice choice);

// Asks for one or more files with the system's open dialog; empty when cancelled.
std::vector<std::filesystem::path> askForFilesToOpen(FileChoice choice);

// Asks where to save a file, suggesting `suggestedName`; empty when cancelled.
std::optional<std::filesystem::path> askForFileToSave(FileChoice choice, const std::wstring& suggestedName);

// False where the system has no way to show a folder in its file manager.
bool canShowFolder();

// Opens the folder in the system's file manager.
void showFolder(const std::filesystem::path& folder);
