#pragma once

#include <string>
#include <vector>

#include "core/animation.h"
#include "core/pose.h"
#include "core/rig.h"

// Editing operations for building animation cycles out of poses.

enum class KeyScope
{
   ChangedOnly,  // channels already animated, or different from the setup pose
   Everything    // every channel, so the frame holds the full pose
};

// Keys `pose` at `frame`. Bones driven by IK are keyed through their targets only.
void keyPose(const Rig& rig, Animation& animation, int frame, const Pose& pose, KeyScope scope);

// Keys a single bone's rotation, translation and scale (only the channels that differ from
// the animation's current value at that frame, or that are already animated).
void keyBone(const Rig& rig, Animation& animation, int frame, int bone, const BoneLocal& local);

void removeKeysAt(Animation& animation, int frame);

// Removes the timelines that hold no keys any more, so they do not show as empty rows.
void dropEmptyTimelines(Animation& animation);

// The bone or slot on the other side of the body: front/back, left/right, _l/_r.
std::string counterpartName(const std::string& name);

// Swaps the pose of paired limbs (offsets from the setup pose trade places).
Pose mirroredPose(const Rig& rig, const Pose& pose);

// Fills the second half of a cycle with the first half, limbs swapped, and closes the loop:
// the classic way to build a walk or run from a contact pose and a passing pose.
void mirrorFirstHalf(const Rig& rig, Animation& animation);

// Keys the first frame's pose again at the loop end, so the cycle returns smoothly.
void closeLoop(const Rig& rig, Animation& animation);

void insertFrames(Animation& animation, int at, int count);
void deleteFrames(Animation& animation, int at, int count);
void reverseAnimation(Animation& animation);

// Moves all keys on `fromFrame` to `toFrame` (replacing keys there).
void moveKeys(Animation& animation, int fromFrame, int toFrame);

// Sets the easing of every key on `frame`.
void setCurveAt(Animation& animation, int frame, const Curve& curve);

Animation newCycle(const std::string& name, int frameCount, double frameMilliseconds);
