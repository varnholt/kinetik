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

// Where the GIF of a mix goes: `<export folder>/gif/mix_<its name>.gif`.
std::filesystem::path mixGifPath(const Project& project, const MixSetup& mix);

// Writes an animated GIF of each mix, with the GIF scale and background of the export settings.
ExportReport exportMixGifs(const Project& project, const std::vector<const MixSetup*>& mixes);
