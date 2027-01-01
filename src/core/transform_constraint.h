#pragma once

#include "core/bone_transform.h"
#include "core/rig.h"

// Spine's transform constraint for one bone, as TransformConstraint of the Spine runtimes computes
// it: the bone takes as much of the target's rotation, position, scale and shear as `mix` says.

// World mode: the bone's new world transform from its own and the target's world transforms.
Affine constrainedWorld(const TransformConstraintData& data, const TransformMix& mix, const Affine& target, const Affine& bone);

// Local mode: the bone's new local transform from its own and the target's local transforms.
BoneLocal constrainedLocal(const TransformConstraintData& data, const TransformMix& mix, const BoneLocal& target, const BoneLocal& bone);

// The same for a constraint with property mappings (Spine 4.3). Both transforms of the target are
// given: `isSourceLocal` says which one is read.
Affine mappedWorld(
   const TransformConstraintData& data,
   const TransformMix& mix,
   const Affine& target,
   const BoneLocal& targetLocal,
   const Affine& bone
);
BoneLocal mappedLocal(
   const TransformConstraintData& data,
   const TransformMix& mix,
   const Affine& target,
   const BoneLocal& targetLocal,
   const BoneLocal& bone
);

// The value of one property of a bone, from its world transform or from its local one: degrees,
// pixels or a scale factor. A shear of 0 is a right angle.
double propertyValue(BoneProperty property, const Affine& world);
double propertyValue(BoneProperty property, const BoneLocal& local);

// True if every mix is 0, so the constraint changes nothing.
bool isOff(const TransformMix& mix);
