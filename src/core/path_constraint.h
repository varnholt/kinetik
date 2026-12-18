#pragma once

#include <vector>

#include "core/affine.h"
#include "core/paths.h"
#include "core/rig.h"

// Spine's path constraint solver, following its runtime step for step so rigs move the same in
// Kinetik, in Spine and in games.

// The world transforms the constraint gives its bones. `bones` are all world transforms before
// the constraint (the chain's included); `pathVertices` is the target path in rig space; and
// `targetBone` is the bone of the path's slot. Returns one transform per bone of the chain.
std::vector<Affine> solvePathConstraint(
   const Rig& rig,
   const PathConstraintData& constraint,
   const PathValue& value,
   const PathAttachment& path,
   const std::vector<Vec2>& pathVertices,
   const std::vector<Affine>& bones,
   int targetBone
);
