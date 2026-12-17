#pragma once

#include <filesystem>
#include <optional>

// Kinds of file the editor asks for.
enum class FileChoice
{
   ProjectOrDrawing,  // a project, a Spine skeleton, or a layered drawing
   LayeredDrawing,    // a Photoshop or Aseprite file
   Video              // a film of a move, for motion from video
};

// False where the editor asks for a path itself, in a popup.
bool hasNativeFileDialog();

// Asks for a file with the system's open dialog; empty when cancelled.
std::optional<std::filesystem::path> askForFileToOpen(FileChoice choice);
