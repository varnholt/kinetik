#pragma once

#include <span>
#include <vector>

#include "core/affine.h"

// Turns a value sampled on every frame into a few keys: the frames to keep so that straight
// lines between them never stray more than `tolerance` from any sample. The first and the last
// frame are always kept. Peaks and turning points are what survive, as an animator would key them.
std::vector<int> framesToKeep(std::span<const double> samples, double tolerance);
std::vector<int> framesToKeep(std::span<const Vec2> samples, double tolerance);

// The tolerance of a key reduction in degrees of a bone's turn, for a detail from 0 (few keys) to
// 1 (every wiggle kept).
double toleranceDegrees(double detail);
