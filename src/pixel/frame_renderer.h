#pragma once

#include <vector>

#include "core/animation_mixer.h"
#include "core/frame_metadata.h"
#include "core/image.h"
#include "core/pose.h"
#include "core/project.h"
#include "core/smooth_frames.h"

// Renders the large art of a pose, as `skin` shows it, into the cell's canvas (cell size x pixel scale).
Image renderLarge(const Project& project, const Pose& pose, const CellLayout& cell, int skin, bool showMarker = false);

// The same at 1/`reduction` of the size, for a quick look while the pose keeps changing.
Image renderLargeReduced(const Project& project, const Pose& pose, const CellLayout& cell, int skin, int reduction);

// Shrinks a large-art render to sprite pixels with the project's palette and settings.
Image shrinkLargeToSprite(const Project& project, const Image& large);

// Renders a pose and shrinks it to sprite pixels.
Image renderSprite(const Project& project, const Pose& pose, const CellLayout& cell, int skin);

// A rectangle of a sprite cell, in sprite pixels.
struct CellArea
{
   int x = 0;
   int y = 0;
   int width = 0;
   int height = 0;

   friend bool operator==(const CellArea&, const CellArea&) = default;
};

// The part of `cell` the art of `framing` falls into (any framing, e.g. from frameAnimations),
// with a pixel around it for the outline, clipped to the cell. Lets a preview show the figure
// large instead of the whole cell.
CellArea figureInCell(const Project& project, const SmoothFraming& framing, const CellLayout& cell);

struct SpriteFrames
{
   std::vector<Image> frames;
   std::vector<int> durationsMs;
   std::vector<int> sourceFrames;        // animation frame of each image (of a mix: its sample)
   std::vector<FrameMetadata> metadata;  // per image of an animation; empty for a mix
};

// All frames of one playthrough (ping-pong unrolled). With `mergeIdentical`, runs of equal
// frames become one frame that lasts longer, unless an event fires on a frame or the hitboxes
// move.
SpriteFrames renderAnimationSprites(const Project& project, const Animation& animation, int skin, bool mergeIdentical);

// One playthrough of a mix as the preview plays it, as `skin` shows it, until its longest track
// has played once, at the mix's speed. Sampled at the shortest frame time of its animations, so
// no frame is missed.
SpriteFrames renderMixSprites(const Project& project, const MixSetup& mix, int skin, bool mergeIdentical);
