#pragma once

#include <vector>

#include "core/project.h"

// Adding, removing and renumbering transform constraints, with their keys and saved poses.

// Makes `bone` copy `target`'s transform. The offsets are set so that nothing moves in the setup
// pose: from there on the bone follows the target's changes. Returns the new constraint.
int addTransformConstraint(Project& project, int bone, int target);

void removeTransformConstraint(Project& project, int constraint);

// Before `bone` is deleted: takes it out of every transform constraint, and removes the ones that
// copy it or have no bone left.
void detachTransformConstraintsFromBone(Project& project, int bone);

// After the bones were renumbered (`newIndex[old]`, -1 for removed ones).
void renumberTransformConstraintBones(Rig& rig, const std::vector<int>& newIndex);

// The offsets that keep `bone` where it is when it copies `target` with all mixes at 1, in the
// constraint's mode, from the world transforms of the setup pose.
void keepInPlace(TransformConstraintData& constraint, const Rig& rig);
