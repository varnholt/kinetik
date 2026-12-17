#pragma once

#include <vector>

#include "core/image.h"
#include "core/pose.h"
#include "core/project.h"

// Renders the large art of a pose into the cell's canvas (cell size x pixel scale).
Image renderLarge(const Project& project, const Pose& pose, const CellLayout& cell, bool showMarker = false);

// Shrinks a large-art render to sprite pixels with the project's palette and settings.
Image shrinkLargeToSprite(const Project& project, const Image& large);

// Renders a pose and shrinks it to sprite pixels.
Image renderSprite(const Project& project, const Pose& pose, const CellLayout& cell);

struct SpriteFrames
{
   std::vector<Image> frames;
   std::vector<int> durationsMs;
   std::vector<int> sourceFrames;  // animation frame of each image
};

// All frames of one playthrough (ping-pong unrolled). With `mergeIdentical`, runs of equal
// frames become one frame that lasts longer.
SpriteFrames renderAnimationSprites(const Project& project, const Animation& animation, bool mergeIdentical);
