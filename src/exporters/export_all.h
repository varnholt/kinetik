#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/project.h"
#include "exporters/exporter.h"

// Writes every export format the project's settings choose (see exporter_registry.h), for the
// given animations and skins. The default skin
// goes into the export folder, every other skin into a folder of its name inside it, with the
// same file names, so a game can swap a whole skin by its folder.
ExportReport exportAnimations(const Project& project, const std::vector<const Animation*>& animations, const std::vector<int>& skins);

// The folder a skin is exported to.
std::filesystem::path skinExportFolder(const Project& project, int skin);

// The skins an export writes: every skin if the settings ask for it, else `shownSkin`.
std::vector<int> skinsToExport(const Project& project, int shownSkin);

// Where the GIF of a mix goes: `<the skin's export folder>/gif/mix_<its name>.gif`.
std::filesystem::path mixGifPath(const Project& project, const MixSetup& mix, int skin);

// Writes an animated GIF of each mix as `skin` shows it, with the GIF scale and background of the
// export settings.
ExportReport exportMixGifs(const Project& project, const std::vector<const MixSetup*>& mixes, int skin);
