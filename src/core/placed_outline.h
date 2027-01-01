#pragma once

#include <string>
#include <vector>

#include "core/affine.h"

// A polygon on a bone as a pose shows it: a hitbox or a mask, with its corners in rig space.
struct PlacedOutline
{
   int slot = 0;
   std::string name;
   std::vector<Vec2> points;
};

// The fewest corners an outline can have.
constexpr size_t minimumOutlineCorners = 3;
