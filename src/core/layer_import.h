#pragma once

#include <string>

#include "core/layered_image.h"
#include "core/project.h"

struct LayerImportSummary
{
   int added = 0;    // new parts, each with its own bone on the root
   int updated = 0;  // parts that were there already and got the new image
   int frames = 0;   // new frame images: other looks of a part from later animation frames
};

// Brings the layers of a drawing into the project as parts. A layer whose name matches a part
// replaces that part's image and keeps its bone, keys and draw order: the rig survives a
// redrawn arm. Any other layer becomes a new part where it was drawn, in the drawing's order,
// on a new bone of its own under the root. A frame image (a later animation frame of a part)
// becomes another image of that part, placed where it was drawn, for part keys to switch to.
// `sourceFile` is remembered for the next import.
LayerImportSummary importLayers(Project& project, const LayeredImage& drawing, const std::string& sourceFile);
