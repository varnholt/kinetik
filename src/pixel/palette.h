#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "core/image.h"

// The sprite's colours. Entry `lineIndex` is the outline colour; the big art's lines in that
// colour become inner lines. An optional `ignoredIndex` marks a colour that the big art uses
// only for joint arcs and that never wins a pixel.
class Palette
{
public:
   static constexpr uint8_t noColor = 0xff;

   Palette() = default;
   explicit Palette(std::vector<Rgba> colors, std::optional<int> ignoredIndex = std::nullopt, int lineIndex = 0);

   const std::vector<Rgba>& colors() const
   {
      return _colors;
   }

   int lineIndex() const
   {
      return _lineIndex;
   }

   std::optional<int> ignoredIndex() const
   {
      return _ignoredIndex;
   }

   bool isEmpty() const
   {
      return _colors.empty();
   }

   // Index of the nearest colour (squared RGB distance; the first one wins a tie).
   uint8_t nearestIndex(Rgba color) const;

private:
   std::vector<Rgba> _colors;
   std::optional<int> _ignoredIndex;
   int _lineIndex = 0;
   // Exact lookup table over all 2^24 colours, filled on first use of each colour.
   std::shared_ptr<std::vector<uint8_t>> _lookup;
};

// palette.json: {"colors": [[r,g,b], ...], "ignore_last": true}
std::optional<Palette> loadPaletteJson(const std::filesystem::path& path);

// Collects the distinct opaque colours of an image (e.g. a reference sprite sheet).
Palette paletteFromImage(const Image& image, int maxColors);

Rgba parseHexColor(const std::string& text);
std::string toHexColor(Rgba color);
