#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/affine.h"
#include "core/image.h"

// A layered drawing (a Photoshop or Aseprite file) as the parts it holds: its visible layers,
// each cropped to the pixels drawn on it. Canvas pixels, y down, (0, 0) at the top left.

struct DrawnLayer
{
   std::string name;
   Image image;
   int left = 0;  // canvas position of the image's top-left pixel
   int top = 0;
   // A later animation frame of the part named here: another image for that part to switch
   // to, not a part of its own. Empty for parts.
   std::string frameOf;
};

struct LayeredImage
{
   int width = 0;
   int height = 0;
   bool isPixelArt = false;         // drawn at sprite size (Aseprite), not as large art
   std::vector<DrawnLayer> layers;  // draw order, back to front; frame images after all parts
};

// Where a part was in the drawing, in canvas pixels.
struct LayerBox
{
   int left = 0;
   int top = 0;
   int width = 0;
   int height = 0;

   friend bool operator==(const LayerBox&, const LayerBox&) = default;
};

// The drawing a project's parts were imported from. Kept so that importing the drawing again
// updates the parts in place, and moves a part only as far as its layer moved.
struct LayerSource
{
   std::string file;   // relative to the project file
   Vec2 rootOnCanvas;  // the canvas pixel where the rig's root sits
   std::map<std::string, LayerBox> parts;
};
