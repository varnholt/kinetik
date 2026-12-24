#pragma once

#include <vector>

#include "core/affine.h"
#include "core/image.h"
#include "motion/body_track.h"

// A camera that pans after a walking person keeps them in the middle of the picture while the
// background slides the other way. Measuring how far the background slid gives back the
// person's way across the scene.

// How far the background of each frame has moved since the first frame, in the frames' pixels.
// The person (the box around the track's joints) is left out of the comparison. A still camera
// gives zeros.
std::vector<Vec2> measureBackgroundShift(const std::vector<Image>& frames, const BodyTrack& track);
