#pragma once

#include <string>
#include <vector>

#include "core/pose.h"
#include "core/project.h"

// Hitboxes: polygons on bones that a game tests for hits (Spine's bounding boxes). Each one sits
// in a slot of its own, so animations can show and hide it like any attachment.

// A hitbox shown in a pose, with its corners in rig space.
struct PlacedHitbox
{
   int slot = -1;
   std::string name;
   std::vector<Vec2> points;
};

// The hitboxes the pose's slots show, in draw order.
std::vector<PlacedHitbox> visibleHitboxes(const Rig& rig, const Pose& pose, const WorldPose& world);

// Adds a hitbox on `bone`, shown from the setup pose on: the outline of the bone's image when it
// has one, else a box along the bone. Returns its slot.
int addHitbox(Project& project, int bone);

// Removes the hitbox `name` of `slot`; the slot goes too when it holds nothing else.
void removeHitbox(Project& project, int slot, const std::string& name);

// Fewer corners than this make no area.
constexpr size_t minimumHitboxCorners = 3;
