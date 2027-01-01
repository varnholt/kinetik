#pragma once

#include <string>
#include <vector>

#include "core/placed_outline.h"
#include "core/pose.h"
#include "core/project.h"

// Hitboxes: polygons on bones that a game tests for hits (Spine's bounding boxes). Each one sits
// in a slot of its own, so animations can show and hide it like any attachment.

// The hitboxes the pose's slots show, in draw order.
std::vector<PlacedOutline> visibleHitboxes(const Rig& rig, const Pose& pose, const WorldPose& world);

// Adds a hitbox on `bone`, shown from the setup pose on: the outline of the bone's image when it
// has one, else a box along the bone. Returns its slot.
int addHitbox(Project& project, int bone);

// The corners a new hitbox or mask on `bone` starts with, in its space: around its picture, else
// along the bone.
std::vector<Vec2> defaultOutline(const Project& project, int bone);

// Removes the hitbox `name` of `slot`; the slot goes too when it holds nothing else.
void removeHitbox(Project& project, int slot, const std::string& name);
