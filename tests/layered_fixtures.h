#pragma once

// Writes small layered drawings for the import tests: Photoshop and Aseprite files built byte
// by byte, as the applications store them.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/image.h"

struct FixtureLayer
{
   std::string name;
   Image image;
   int left = 0;
   int top = 0;
   bool isVisible = true;
   uint8_t opacity = 255;
   int groupLevel = 0;        // Aseprite: how deep in groups; Photoshop: see `FixtureGroup`
   bool isGroup = false;      // Aseprite group layer (no pixels)
   bool isCompressed = true;  // RLE (Photoshop) or zlib (Aseprite) instead of raw pixels
};

// Photoshop groups wrap a run of layers: `first` to `last` (indexes, bottom to top).
struct FixtureGroup
{
   std::string name;
   size_t first = 0;
   size_t last = 0;
   bool isVisible = true;
};

// `layers` bottom to top.
std::vector<uint8_t> photoshopFile(int width, int height, const std::vector<FixtureLayer>& layers, const std::vector<FixtureGroup>& groups);
std::vector<uint8_t> asepriteFile(int width, int height, const std::vector<FixtureLayer>& layers);

void writeFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes);
