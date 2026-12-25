#pragma once

#include <vector>

#include "core/mesh.h"
#include "core/rig.h"

// Weights: how strongly each point of a mesh follows each bone. Changing them never moves a point
// in the setup pose; it changes how the point moves when the bones do.

// Smooth weights to the bones near the picture: the part's own bone, bones that run through the
// picture, and the bone above it when their joint lies in the picture (an elbow). A point follows
// the bones closest to it most, and blends between them across a joint.
void autoWeights(const Rig& rig, int slot, Mesh& mesh);

enum class WeightBrush
{
   More,   // the point follows the brush's bone more
   Less,   // ... less, and its other bones more
   Smooth  // weights blend with the neighbouring points' (softens a joint)
};

// One dab of the weight brush, in rig space of the setup pose.
struct WeightDab
{
   WeightBrush brush = WeightBrush::More;
   int bone = 0;
   Vec2 centre;
   double radius = 1;
   double strength = 0.1;  // how much a point right under the centre changes, 0 to 1
};

// Paints one dab onto the points of `slot`'s mesh within its radius, fading towards its edge.
void paintWeights(const Rig& rig, int slot, Mesh& mesh, const WeightDab& dab);

// The weight of `bone` on every point of `mesh` (0 where the point does not follow it).
std::vector<double> weightsOf(const Mesh& mesh, int bone);

// The bones the mesh is bound to, in index order: those its points may follow, also with a weight
// of 0 (as Spine binds a mesh to chosen bones).
std::vector<int> boundBones(const Mesh& mesh);

// Binds the mesh to `bone`: every point follows it with a weight of 0, until weights are painted
// or typed. No point moves.
void bindBone(const Rig& rig, Mesh& mesh, int bone);

// Unbinds `bone`: its share of each point goes to the point's other bones, and a point that
// followed only it follows the nearest other bound bone. No point moves in the setup pose. False,
// and nothing changes, when it is the mesh's last bone.
bool unbindBone(const Rig& rig, Mesh& mesh, int bone);

// Of `candidates`, the bone whose line runs closest to `point` (rig space, setup pose); -1 if none.
int nearestBoneTo(const Rig& rig, Vec2 point, const std::vector<int>& candidates);

// Sets the weight of `bone` on each of `points` to `weight` (0 to 1); the point's other bones share
// the rest as they did before. No point moves in the setup pose.
void setWeight(const Rig& rig, Mesh& mesh, const std::vector<int>& points, int bone, double weight);
