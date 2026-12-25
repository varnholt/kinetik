#pragma once

#include <filesystem>
#include <vector>

#include "core/image.h"

// Writes `frames` as one animated PNG that loops forever, each frame shown for
// `frameMilliseconds`. Animated PNGs keep full colour and transparency and play in every web
// browser; they need no extra program to write.
bool saveAnimatedPng(const std::filesystem::path& path, const std::vector<Image>& frames, double frameMilliseconds);
// The same for frames that may repeat, like a looped animation.
bool saveAnimatedPng(const std::filesystem::path& path, const std::vector<const Image*>& frames, double frameMilliseconds);
