#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "io/spine_json.h"

// A Spine skeleton file in either format: binary for a .skel file, JSON for any other.
bool isSpineBinaryFile(const std::filesystem::path& path);

SpineLoadResult loadSpineSkeleton(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings);

// Writes the document in the format the file name asks for; `error` says why it failed.
bool saveSpineSkeleton(const SpineDocument& document, const std::filesystem::path& path, std::string& error);
