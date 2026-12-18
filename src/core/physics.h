#pragma once

#include <vector>

#include "core/animation.h"
#include "core/pose.h"
#include "core/rig.h"

// Follow-through: bones that sway behind the movement and settle by themselves, as Spine 4.2's
// physics constraints make them. The sway is simulated at a fixed step from the start of the
// animation, so the same animation always gives the same frames, in the editor and in every
// export.

// The pose of every frame of `animation` (0 .. frameCount - 1) with the sway of the rig's physics
// constraints. A loop or ping-pong is played until it repeats before its frames are taken, so its
// end flows into its start; a once-only animation starts at rest. Without physics constraints
// these are the sampled poses.
std::vector<Pose> framePoses(const Rig& rig, const Animation& animation);

// One frame of framePoses (any frame number, wrapped into the animation). For many frames of one
// animation, framePoses is faster.
Pose framePose(const Rig& rig, const Animation& animation, int frame);

// The physics settings of every constraint at `frame` of `animation`: the setup values, changed by
// the animation's physics keys.
std::vector<PhysicsValue> samplePhysics(const Rig& rig, const Animation& animation, double frame);

// True if some physics constraint sways in `animation` (its mix is above 0 at some point).
bool hasSway(const Rig& rig, const Animation& animation);

// The bones the physics constraints move in `animation`: those of the constraints that sway in it.
std::vector<int> swayingBones(const Rig& rig, const Animation& animation);

// Keys the sway of `animation` on every frame of the swaying bones and turns their physics off in
// this animation, so the motion can be edited by hand or played by runtimes without physics.
void bakeSwayToKeys(const Rig& rig, Animation& animation);
