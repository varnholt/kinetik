#pragma once

#include <filesystem>
#include <string>
#include <vector>

// True when the extension of `file` is one of `kinds` (lower case, with the dot), in any case:
// "HERO.PNG" is of the kind ".png".
bool hasFileKind(const std::filesystem::path& file, const std::vector<std::string>& kinds);
