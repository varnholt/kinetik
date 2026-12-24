#pragma once

#include <string>
#include <vector>

#include "core/layered_image.h"

// What a layered file reader hands on: the visible pixel layers with the groups they sit in,
// before groups are merged and layers are cropped and named as parts.

struct StackedLayer
{
   std::string name;
   std::vector<std::string> groups;  // the groups holding the layer, outermost first
   Image image;                      // straight alpha, the layer's opacity already applied
   int left = 0;
   int top = 0;
};

struct LayerStack
{
   int width = 0;
   int height = 0;
   std::vector<StackedLayer> layers;  // visible layers only, back to front: the first frame
   // Animated drawings (Aseprite): the visible layers of every later frame, as `layers` holds
   // the first one.
   std::vector<std::vector<StackedLayer>> laterFrames;
};

// Scales the alpha of every pixel by `opacity` (0..255).
void applyOpacity(Image& image, int opacity);

// Turns the stack into parts: groups tagged "[merge]" become one part, every other layer is
// its own part; each part is cropped to its drawn pixels and gets a unique name that is safe
// as a file name. Empty layers are left out. A part that looks different in a later frame gets
// that look as a frame image ("mouth_3" for frame 3 of "mouth"), once per different look.
LayeredImage partsOf(const LayerStack& stack);
