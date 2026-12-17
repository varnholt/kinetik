#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/project.h"

struct ExportReport
{
   std::vector<std::filesystem::path> written;
   std::vector<std::string> errors;
};

// Writes every export the project's settings ask for, for the given animations:
// engine spriteset (sheet + animations JSON), Aseprite JSON, GIFs, PNG frames.
ExportReport exportAnimations(const Project& project, const std::vector<const Animation*>& animations);
