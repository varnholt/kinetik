#pragma once

#include <map>
#include <optional>
#include <vector>

#include "core/affine.h"
#include "core/animation.h"
#include "core/bone_transform.h"
#include "core/rig.h"

// Local bone transforms, visible attachments, slot colours, draw order, constraint settings and
// pushed mesh points at one moment.
struct Pose
{
   friend bool operator==(const Pose&, const Pose&) = default;

   std::vector<BoneLocal> bones;
   std::vector<AttachmentName> attachments;        // by slot
   std::vector<IkValue> ik;                        // by IK constraint
   std::vector<PathValue> paths;                   // by path constraint
   std::vector<TransformMix> transforms;           // by transform constraint
   std::vector<SliderValue> sliders;               // by slider
   std::vector<Color> colors;                      // by slot
   DrawOrder drawOrder;                            // every slot, back to front
   std::map<DeformTarget, VertexOffsets> deforms;  // meshes and paths without an entry are not pushed
   std::map<DeformTarget, int> sequenceIndices;    // sequence pictures without an entry show their setup image
   std::vector<std::optional<Color>> darkColors;   // by slot: tint black (RGB), none without it

   // The local transforms already hold what the constraints and the sway did (see
   // solveWithPhysics): solving such a pose only runs forward kinematics, so IK does not pull the
   // bones again after the sway moved them.
   bool isSolved = false;
};

// World transforms of all bones (y up, root at the origin) after IK.
struct WorldPose
{
   std::vector<Affine> bones;

   Vec2 origin(int bone) const
   {
      return {bones[bone].tx, bones[bone].ty};
   }

   Vec2 tip(int bone, double length) const
   {
      return bones[bone].apply({length, 0});
   }
};

Pose setupPose(const Rig& rig);
Pose samplePose(const Rig& rig, const Animation& animation, double frame);

// Forward kinematics, then the IK, transform and path constraints in their order. The pose's
// local transforms of constrained bones are not changed; use `bakeIk` to read them back. Path
// constraints follow the paths `skin` shows (a skin can hold paths of its own).
WorldPose solveWorld(const Rig& rig, const Pose& pose, int skin = defaultSkin);

// Local transforms as the constraints left them, so they can be keyed as plain ones.
Pose bakeIk(const Rig& rig, const Pose& pose, int skin = defaultSkin);

// solveWorld and bakeIk in one go: `pose` receives the local rotations the IK left.
WorldPose solveAndBakeIk(const Rig& rig, Pose& pose, int skin = defaultSkin);

// What the physics constraints do to a pose while it is solved.
class PhysicsStep
{
public:
   virtual ~PhysicsStep() = default;

   // Called in the constraints' order with the pose and the world transforms solved so far;
   // changes both.
   virtual void run(int constraint, Pose& pose, WorldPose& world) = 0;
};

// solveAndBakeIk with the physics constraints in their place among the others, run by
// `physicsStep` (Spine's update order). `pose` is marked as solved.
WorldPose solveWithPhysics(const Rig& rig, Pose& pose, PhysicsStep& physicsStep);

// Recomputes the world transforms of `bone` and the bones below it from the local transforms of
// `pose`, without IK (e.g. after one bone of a pose solved with solveAndBakeIk changed).
void updateWorldBelow(const Rig& rig, const Pose& pose, WorldPose& world, int bone);

// Rotates `bone` and up to `chainLength - 1` of its ancestors so the bone's tip reaches
// `target` (world space). Used by the pose tool for chains without an IK constraint.
void reachWithChain(const Rig& rig, Pose& pose, int bone, int chainLength, Vec2 target);

// Rotates `bone` so its axis points at `target` (world space).
void aimBone(const Rig& rig, Pose& pose, int bone, Vec2 target);

// Moves `bone` so its origin lands on `target` (world space).
void moveBoneTo(const Rig& rig, Pose& pose, int bone, Vec2 target);

// Blends two poses (t = 0 gives a, 1 gives b). Colours and pushed mesh points blend; attachments,
// the draw order and IK switches (bend, stretch, compress) change at the halfway point.
Pose blendPoses(const Pose& a, const Pose& b, double t);

// Blends the tint black of two poses (t = 0 gives a, 1 gives b); a slot with tint black in only
// one of them switches at the halfway point.
std::vector<std::optional<Color>>
blendDarkColors(const std::vector<std::optional<Color>>& a, const std::vector<std::optional<Color>>& b, double t);

// Blends pushed mesh points (t = 0 gives a, 1 gives b); a mesh pushed in only one of them blends
// with no push.
std::map<DeformTarget, VertexOffsets>
blendDeforms(const std::map<DeformTarget, VertexOffsets>& a, const std::map<DeformTarget, VertexOffsets>& b, double t);
