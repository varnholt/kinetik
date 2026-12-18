#include "pixel/shrinker.h"

#include <algorithm>

namespace
{
constexpr int transparent = -1;

struct BlockCounts
{
   std::vector<int> perColor;
   int opaque = 0;
   int maxAlpha = 0;  // the sprite pixel's alpha: below 255 only where a part fades
};

struct Grid
{
   int width = 0;
   int height = 0;
   std::vector<bool> cells;

   bool at(int x, int y) const
   {
      return (x >= 0) && (y >= 0) && (x < width) && (y < height) && cells[static_cast<size_t>(y) * width + x];
   }
};

// A pixel counts as covered when it has at least half the alpha of the most opaque pixel of its
// block, so a part faded by its colour keys keeps its shape (and its fade) instead of vanishing
// below half alpha. Without fades this is the usual half alpha.
BlockCounts countBlock(const Image& render, const Palette& palette, int bx, int by, int scale)
{
   BlockCounts counts;
   counts.perColor.assign(palette.colors().size(), 0);
   int& maxAlpha = counts.maxAlpha;
   for (int y = by * scale; y < (by + 1) * scale; ++y)
   {
      for (int x = bx * scale; x < (bx + 1) * scale; ++x)
      {
         maxAlpha = std::max(maxAlpha, int{render.at(x, y).a});
      }
   }
   const int coveredAlpha = std::max(1, (maxAlpha + 1) / 2);
   for (int y = by * scale; y < (by + 1) * scale; ++y)
   {
      for (int x = bx * scale; x < (bx + 1) * scale; ++x)
      {
         const Rgba& p = render.at(x, y);
         if (p.a >= coveredAlpha)
         {
            ++counts.perColor[palette.nearestIndex(p)];
            ++counts.opaque;
         }
      }
   }
   return counts;
}

// The winning fill colour, or -1 if the block holds only lines and ignored colours.
int dominantFillColor(const BlockCounts& counts, const Palette& palette)
{
   int best = transparent;
   int bestCount = 0;
   for (size_t i = 0; i < counts.perColor.size(); ++i)
   {
      const int index = static_cast<int>(i);
      if ((index == palette.lineIndex()) || (palette.ignoredIndex() == index))
      {
         continue;
      }
      if (counts.perColor[i] > bestCount)
      {
         bestCount = counts.perColor[i];
         best = index;
      }
   }
   return best;
}

bool isOutlinePixel(const Grid& opaque, int x, int y)
{
   return opaque.at(x, y) && !(opaque.at(x, y - 1) && opaque.at(x, y + 1) && opaque.at(x - 1, y) && opaque.at(x + 1, y));
}

// Pixels at the bottom edge of a boot sole: open below, closed above and on both sides.
bool isOpenSoleEdge(const Grid& opaque, const Image& sprite, int x, int y, const std::vector<Rgba>& soleColors)
{
   const bool belowEmpty = !opaque.at(x, y + 1);
   const bool sideOrTopEmpty = !(opaque.at(x - 1, y) && opaque.at(x + 1, y)) || !opaque.at(x, y - 1);
   const bool isSole = std::ranges::find(soleColors, sprite.at(x, y)) != soleColors.end();
   return belowEmpty && !sideOrTopEmpty && isSole;
}
}  // namespace

Image shrinkToSprite(const Image& render, const Palette& palette, const ShrinkSettings& settings)
{
   const int scale = settings.scale;
   const int width = render.width / scale;
   const int height = render.height / scale;
   Image sprite(width, height);
   if (palette.isEmpty() || (width == 0) || (height == 0))
   {
      return sprite;
   }

   const Rgba lineColor = palette.colors()[palette.lineIndex()];
   const int halfBlock = scale * scale / 2;

   Grid opaque{width, height, std::vector<bool>(static_cast<size_t>(width) * height)};
   Grid innerLine = opaque;
   for (int by = 0; by < height; ++by)
   {
      for (int bx = 0; bx < width; ++bx)
      {
         const BlockCounts counts = countBlock(render, palette, bx, by, scale);
         if (counts.opaque < halfBlock)
         {
            continue;
         }
         const size_t cell = static_cast<size_t>(by) * width + bx;
         opaque.cells[cell] = true;
         const int fill = dominantFillColor(counts, palette);
         const int lineCount = counts.perColor[palette.lineIndex()];
         innerLine.cells[cell] = (fill == transparent) || (lineCount >= settings.innerLineShare * counts.opaque);
         sprite.at(bx, by) = (fill == transparent) ? lineColor : palette.colors()[fill];
         sprite.at(bx, by).a = static_cast<uint8_t>(counts.maxAlpha);
      }
   }

   Image result = sprite;
   for (int y = 0; y < height; ++y)
   {
      for (int x = 0; x < width; ++x)
      {
         const bool outline =
            settings.drawOutline && isOutlinePixel(opaque, x, y) && !isOpenSoleEdge(opaque, sprite, x, y, settings.soleColors);
         if (outline || innerLine.at(x, y))
         {
            result.at(x, y) = {lineColor.r, lineColor.g, lineColor.b, sprite.at(x, y).a};
         }
      }
   }
   return result;
}
