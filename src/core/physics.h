#pragma once

#include <vector>

#include "core/animation.h"
#include "core/pose.h"
#include "core/rig.h"

// Follow-through: bones that sway behind the movement and settle by themselves, as Spine 4.2's
// physics constraints make them. The sway is worked out as Spine's runtime does it (each
// constraint in its place among the IK and path constraints, in steps of 1 / fps), updated 60
// times a second from the start of the animation, so the same animation always gives the same
// frames, in the editor and in every export.

// What one physics constraint carries from one update to the next (Spine's PhysicsConstraint
// state).
struct PhysicsState
{
   bool isAtRest = true;
   double remaining = 0;  // seconds not yet simulated, less than one step
   Vec2 lastOrigin;       // the animated origin at the last update, for the inertia of the move
   Vec2 previousOrigin;   // the swayed origin at the last update
   Vec2 tip;              // the swayed bone's axis times its length at the last update
   Vec2 moveOffset;
   Vec2 moveVelocity;
   double turnOffset = 0;
   double turnVelocity = 0;
   double stretchOffset = 0;
   double stretchVelocity = 0;
};

// The sway of every physics constraint of a rig, moved on update by update over the poses a
// caller gives it: an animation, or several mixed as a game plays them.
class SwaySimulation
{
public:
   explicit SwaySimulation(const Rig& rig);

   // Moves time on by `seconds` while the animation shows `pose` with the physics settings
   // `values`, and returns `pose` solved, with the constraints and the sway.
   Pose update(Pose pose, const std::vector<PhysicsValue>& values, double seconds);

   // `pose` solved with the sway as it is now, without moving time on.
   Pose apply(Pose pose, const std::vector<PhysicsValue>& values) const;

   // Lets the sway of `constraint` (or of allPhysicsConstraints) start over from rest.
   void reset(int constraint);

   // The largest difference of any value of the state from `other`'s.
   double differenceFrom(const SwaySimulation& other) const;

private:
   const Rig* _rig;
   std::vector<PhysicsState> _states;
};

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

// Keys the sway of `animation` on every frame of the swaying bones and turns their physics off in
// this animation, so the motion can be edited by hand or played by runtimes without physics.
void bakeSwayToKeys(const Rig& rig, Animation& animation);
