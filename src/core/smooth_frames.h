#pragma once

#include <vector>

#include "core/affine.h"
#include "core/image.h"
#include "core/pose.h"
#include "core/project.h"

// Smooth output: the art at full resolution (or any size), anti-aliased, on a transparent
// background, with no pixel conversion. The counterpart of the pixel art path in src/pixel.

// Where the frames of an animation sit: one canvas size for every frame, so the character stays
// in place from frame to frame.
struct SmoothFraming
{
   Affine view;  // rig space (y up) to canvas pixels (y down)
   int width = 0;
   int height = 0;
};

// A canvas that fits every frame of `animation` as `skin` shows it, with the art `scale` times
// its own size (1: one part image pixel per canvas pixel).
SmoothFraming frameAnimation(const Project& project, const Animation& animation, int skin, double scale);

// Renders a pose smoothly into a canvas of the framing's size.
Image renderSmooth(const Project& project, const Pose& pose, const SmoothFraming& framing, int skin);

// Every frame of one playthrough of `animation` (ping-pong unrolled), rendered smoothly.
struct SmoothFrames
{
   std::vector<Image> frames;
   double frameMilliseconds = 0;
};
SmoothFrames renderSmoothFrames(const Project& project, const Animation& animation, int skin, double scale);
