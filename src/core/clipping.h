#pragma once

#include <array>
#include <vector>

#include "core/pose.h"
#include "core/rig.h"
#include "core/slot_values.h"

// Masks (Spine's clipping attachments): a slot showing a mask clips the parts drawn after it, up
// to its end slot, to the mask's outline, as the Spine runtimes draw them.

// Where the corners of `clipping`'s outline are on `world`, in rig space.
std::vector<Vec2> clippingOutline(const ClippingAttachment& clipping, const WorldPose& world);

// Per entry of `order`: the outline (rig space) that clips that slot's part, or none. Like the
// Spine runtimes, one mask clips at a time; a mask shown while another clips is ignored.
std::vector<std::vector<Vec2>> clipOutlines(const Rig& rig, const Pose& pose, const WorldPose& world, const DrawOrder& order);

// True when `point` lies inside `outline` (even-odd, so a crossing outline still clips somewhere).
bool isInsideOutline(const std::vector<Vec2>& outline, Vec2 point);

// A triangle corner of a picture: where it is, and the spot of the image it shows.
struct TexturedPoint
{
   Vec2 position;
   Vec2 uv;
};

using TexturedTriangle = std::array<TexturedPoint, 3>;

// The parts of `triangles` inside `outline`, cut into triangles, their image spots carried along.
// An empty outline clips nothing.
std::vector<TexturedTriangle> clippedTriangles(const std::vector<Vec2>& outline, const std::vector<TexturedTriangle>& triangles);
