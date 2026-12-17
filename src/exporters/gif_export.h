#pragma once

#include <filesystem>
#include <vector>

#include "core/image.h"

// Writes an animated GIF (looping) of sprite frames, scaled up with hard pixels over a solid
// background.
bool saveAnimatedGif(
   const std::filesystem::path& path,
   const std::vector<Image>& frames,
   const std::vector<int>& durationsMs,
   int scale,
   Rgba background
);
