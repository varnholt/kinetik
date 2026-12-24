#pragma once

#include <span>
#include <vector>

#include "core/affine.h"
#include "core/animation.h"

// Turns a value sampled on every frame into a few keys: the frames to keep so that straight
// lines between them never stray more than `tolerance` from any sample. The first and the last
// frame are always kept. Peaks and turning points are what survive, as an animator would key them.
std::vector<int> framesToKeep(std::span<const double> samples, double tolerance);
std::vector<int> framesToKeep(std::span<const Vec2> samples, double tolerance);

// Turns a value sampled on every frame into few keys that ease, as an animator would key it:
// keys at the turns of a move, and between them the bezier curve that follows the samples best.
// No sample strays more than `tolerance` from the curves. A stretch a straight line covers
// stays linear. Key frames are sample indices; move keys ease x and y each on their own curve.
Keys<double> easedKeys(std::span<const double> samples, double tolerance);
Keys<Vec2> easedKeys(std::span<const Vec2> samples, double tolerance);

// The frames that key an IK setting, which holds until the next key (an elbow switching sides
// happens at once): the first frame, each frame where it changes, and the last.
std::vector<int> framesOfChange(std::span<const IkValue> samples);

// The tolerance of a key reduction in degrees of a bone's turn, for a detail from 0 (few keys) to
// 1 (every wiggle kept).
double toleranceDegrees(double detail);
