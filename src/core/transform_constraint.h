#pragma once

#include "core/bone_transform.h"
#include "core/rig.h"

// Spine's transform constraint for one bone, as TransformConstraint of the Spine runtimes computes
// it: the bone takes as much of the target's rotation, position, scale and shear as `mix` says.

// World mode: the bone's new world transform from its own and the target's world transforms.
Affine constrainedWorld(const TransformConstraintData& data, const TransformMix& mix, const Affine& target, const Affine& bone);

// Local mode: the bone's new local transform from its own and the target's local transforms.
BoneLocal constrainedLocal(const TransformConstraintData& data, const TransformMix& mix, const BoneLocal& target, const BoneLocal& bone);

// True if every mix is 0, so the constraint changes nothing.
bool isOff(const TransformMix& mix);
