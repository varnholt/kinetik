#pragma once

#include <set>
#include <vector>

#include "core/affine.h"
#include "core/animation.h"
#include "core/pose.h"
#include "core/rig.h"

// Motion paths: the arc a bone's tip travels over an animation, and editing the animation by
// moving points of that arc, like an animator's arc tracing.

// The point of `bone` a motion path follows: the tip, or the origin of IK targets and bones
// without length.
Vec2 trackedPoint(const Rig& rig, const WorldPose& world, int bone);

// The tracked point of `bone` on every frame of `framePoses` (as framePoses() gives them, so
// sway and constraints are in).
std::vector<Vec2> motionTrail(const Rig& rig, const std::vector<Pose>& framePoses, int bone);

// The frames on which the path of `bone` is keyed: keys of the bone, its parents, or the IK
// target that moves it.
std::set<int> keyedPathFrames(const Rig& rig, const Animation& animation, int bone);

// Keys the pose on `frame` so the tracked point of `bone` lands on `target` (world space, without
// sway). The chain follows as when posing: an IK target moves, or the bone and its parent turn.
// An in-between frame becomes a key.
void movePathPoint(const Rig& rig, Animation& animation, int frame, int bone, Vec2 target);

// Evens out the timing between `firstFrame` and `lastFrame`: the frames between them are keyed
// so the tracked point moves the same distance each frame, along the same arc.
void evenOutPathSpacing(const Rig& rig, Animation& animation, int bone, int firstFrame, int lastFrame);
