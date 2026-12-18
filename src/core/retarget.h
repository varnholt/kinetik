#pragma once

#include <string>
#include <vector>

#include "core/animation.h"
#include "core/rig.h"

// Copying animations from one character to another with other proportions and bone names.

// How a bone of the target found its bone in the source.
enum class BoneMatchReason
{
   None,         // no bone in the source: it keeps its setup pose
   Name,         // the same name
   SimilarName,  // the same body part and side under another naming (l_arm, LeftUpperArm)
   Hierarchy,    // a child of matched bones, pointing the same way
   IkTarget,     // the target of a matched IK chain
   Picked        // chosen by hand
};

struct BoneMapping
{
   std::vector<int> sourceOf;             // by target bone: the source bone it copies, or -1
   std::vector<BoneMatchReason> reasons;  // by target bone

   int matchedCount() const;
   void pick(int targetBone, int sourceBone);
};

// Matches every bone of `target` to a bone of `source`: equal names first, then names that mean
// the same body part and side (front and back limbs meet the left or right limb drawn in the
// same place), then IK targets of matched chains, then children of matched bones by their
// direction.
BoneMapping matchBones(const Rig& source, const Rig& target);

// The animations made for `target`, and what could not be carried over.
struct RetargetResult
{
   std::vector<Animation> animations;
   std::vector<EventData> newEvents;  // events the target rig lacks; the animations count them after its own
   std::vector<std::string> notes;
};

// Transfers `animations` of `source` to `target`. Rotations stay relative to each rig's setup
// pose; moves are scaled by the leg length (hips, travel, stride) or, for IK targets, by the
// length of their limb, and turned into the target's parent space; keys of bones, slots and IK
// chains the target lacks are skipped with a note; target bones without a match keep their
// setup pose. Moved knees and elbows bend the source's way.
RetargetResult
retargetAnimations(const Rig& source, const std::vector<Animation>& animations, const Rig& target, const BoneMapping& mapping);

// Adds the result to a rig and its animations: new events go to the rig, animations replace the
// ones with the same name (keeping their sprite cell) or are appended.
void applyRetarget(Rig& rig, std::vector<Animation>& animations, RetargetResult result);

// Leg length of a standing rig: its two-bone IK legs, else its height. The scale of moves.
double legLength(const Rig& rig);
