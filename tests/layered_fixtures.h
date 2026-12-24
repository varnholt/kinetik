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

// How a Photoshop file stores its pixels. 16-bit files keep their layers in an "Lr16" block, as
// Photoshop writes them; zip compression is used by Photoshop for 16-bit files.
struct PhotoshopFormat
{
   enum class Mode
   {
      Rgb,
      Cmyk,
      Grayscale
   };

   Mode mode = Mode::Rgb;
   int depth = 8;
   bool isZipped = false;     // instead of raw or RLE (see FixtureLayer::isCompressed)
   bool isPredicted = false;  // zip with each sample stored as the difference to the one before
};

// A cel of a later Aseprite frame: an image of `layer`, or the same cel as frame 1 (`isLinked`).
struct FixtureCel
{
   int frame = 1;  // 0 is the first frame
   size_t layer = 0;
   Image image;
   int left = 0;
   int top = 0;
   bool isLinked = false;
};

// `layers` bottom to top.
std::vector<uint8_t> photoshopFile(
   int width,
   int height,
   const std::vector<FixtureLayer>& layers,
   const std::vector<FixtureGroup>& groups,
   const PhotoshopFormat& format = {}
);
// The layers' cels make frame 1; `laterCels` add frames after it.
std::vector<uint8_t>
asepriteFile(int width, int height, const std::vector<FixtureLayer>& layers, const std::vector<FixtureCel>& laterCels = {});

void writeFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes);
