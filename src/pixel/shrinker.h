#pragma once

#include <vector>

#include "core/image.h"
#include "pixel/palette.h"

struct ShrinkSettings
{
   friend bool operator==(const ShrinkSettings&, const ShrinkSettings&) = default;

   int scale = 16;  // large-art pixels per sprite pixel
   // Share of a block covered by the big art's line colour that keeps a dark inner line
   // (e.g. where an arm crosses the jacket).
   double innerLineShare = 0.15;
   bool drawOutline = true;
   // Colours of boot soles: an outline pixel under them is left open, so feet stand on the
   // ground without a line.
   std::vector<Rgba> soleColors;
};

// Shrinks a render of the large art to sprite pixels. The render's pixel grid must line up
// with blocks of `scale` x `scale` starting at (0, 0).
//
// Per sprite pixel: the most common palette colour of its block (the big art's lines and
// ignored colours left out), then a fresh 1 px outline around the silhouette plus inner lines
// where the big art draws lines inside the figure.
Image shrinkToSprite(const Image& render, const Palette& palette, const ShrinkSettings& settings);
