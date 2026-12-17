#include "pixel/palette.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>

namespace
{
constexpr size_t colorCount = size_t{1} << 24;
constexpr uint8_t opaqueThreshold = 128;

uint32_t packed(Rgba c)
{
   return (uint32_t{c.r} << 16) | (uint32_t{c.g} << 8) | uint32_t{c.b};
}
}  // namespace

Palette::Palette(std::vector<Rgba> colors, std::optional<int> ignoredIndex, int lineIndex)
    : _colors(std::move(colors)),
      _ignoredIndex(ignoredIndex),
      _lineIndex(lineIndex),
      _lookup(std::make_shared<std::vector<uint8_t>>(colorCount, noColor))
{
}

uint8_t Palette::nearestIndex(Rgba color) const
{
   if (_colors.empty())
   {
      return noColor;
   }
   uint8_t& cached = (*_lookup)[packed(color)];
   if (cached != noColor)
   {
      return cached;
   }
   int best = 0;
   int bestDistance = std::numeric_limits<int>::max();
   for (size_t i = 0; i < _colors.size(); ++i)
   {
      const int dr = int{color.r} - _colors[i].r;
      const int dg = int{color.g} - _colors[i].g;
      const int db = int{color.b} - _colors[i].b;
      const int distance = dr * dr + dg * dg + db * db;
      if (distance < bestDistance)
      {
         bestDistance = distance;
         best = static_cast<int>(i);
      }
   }
   cached = static_cast<uint8_t>(best);
   return cached;
}

std::optional<Palette> loadPaletteJson(const std::filesystem::path& path)
{
   std::ifstream in(path);
   if (!in)
   {
      return std::nullopt;
   }
   const nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
   if (j.is_discarded() || !j.contains("colors"))
   {
      return std::nullopt;
   }
   std::vector<Rgba> colors;
   for (const auto& c : j["colors"])
   {
      colors.push_back({c[0].get<uint8_t>(), c[1].get<uint8_t>(), c[2].get<uint8_t>(), 255});
   }
   std::optional<int> ignored;
   if (j.value("ignore_last", false) && !colors.empty())
   {
      ignored = static_cast<int>(colors.size()) - 1;
   }
   return Palette(std::move(colors), ignored, j.value("line_index", 0));
}

Palette paletteFromImage(const Image& image, int maxColors)
{
   std::map<uint32_t, int> counts;
   for (const Rgba& p : image.pixels)
   {
      if (p.a >= opaqueThreshold)
      {
         ++counts[packed(p)];
      }
   }
   std::vector<std::pair<int, uint32_t>> byCount;
   for (const auto& [color, count] : counts)
   {
      byCount.emplace_back(count, color);
   }
   std::ranges::sort(byCount, std::greater{});
   std::vector<Rgba> colors{{0, 0, 0, 255}};
   for (const auto& [count, color] : byCount)
   {
      if (static_cast<int>(colors.size()) >= maxColors)
      {
         break;
      }
      const Rgba c{static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 8), static_cast<uint8_t>(color), 255};
      if (c != colors.front())
      {
         colors.push_back(c);
      }
   }
   return Palette(std::move(colors));
}

Rgba parseHexColor(const std::string& text)
{
   unsigned value = 0;
   const char* start = (!text.empty() && (text[0] == '#')) ? text.c_str() + 1 : text.c_str();
   std::sscanf(start, "%x", &value);
   return {static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value), 255};
}

std::string toHexColor(Rgba color)
{
   char buffer[8];
   std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.r, color.g, color.b);
   return buffer;
}
