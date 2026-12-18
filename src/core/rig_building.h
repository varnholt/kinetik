#pragma once

#include <functional>
#include <string>

#include "core/affine.h"
#include "core/project.h"

// Building a character from images, as Rig mode does it: parts (an image on its own bone),
// pivots, bones, parents, draw order, and hands and feet that get their IK set up.
//
// All positions are in rig space of the setup pose (y up), without IK. Every change keeps the
// project's animations and saved poses in step with the rig: keys stay with their bone or part,
// whatever moves in the lists.

// The bone that holds everything (the first bone without a parent); one is created if missing.
int ensureRootBone(Project& project);

// Adds a part: a new bone at `centre` with a slot on top of the draw order that shows the image,
// upright and centred there. The bone points down the image's longer side. Returns the slot.
int addPart(Project& project, const std::string& imageName, int width, int height, Vec2 centre);

// Adds a bone without an image from `start` to `end` under `parent`. Returns the bone.
int addBone(Project& project, int parent, Vec2 start, Vec2 end);

// Moves `bone` so its origin lands on `target`; everything attached to it comes along.
void moveBone(Rig& rig, int bone, Vec2 target);

// Moves the pivot (the point the bone turns around) to `pivot`. The bone keeps pointing at its
// tip; its images and child bones stay where they are.
void movePivot(Rig& rig, int bone, Vec2 pivot);

// Turns `bone` towards `tip` and makes it reach there. Its images and child bones stay in place.
void aimBone(Rig& rig, int bone, Vec2 tip);

// Attaches `bone` to `parent` without moving anything on screen. False (and no change) when
// `parent` is the bone itself or lies below it.
bool setParent(Project& project, int bone, int parent);

// Hangs `bone` on `parent` the way dropping a part onto another does in Rig mode: attached
// without moving, and the first bone hung on a part that hangs on something itself turns that
// part's bone towards its joint, as the bones of a limb point at the next joint. IK targets
// follow. False (and no change) when `setParent` refuses.
bool hangOn(Project& project, int bone, int parent);

// Attaches a part's image to another bone, keeping it in place.
void setSlotBone(Rig& rig, int slot, int bone);

// Renames a part (and its own bone, which carries the same name) or a bone. False when the
// name is empty or already taken.
bool renamePart(Rig& rig, int slot, const std::string& name);
bool renameBone(Rig& rig, int bone, const std::string& name);

// Removes a part and, when no other part uses it, its own bone.
void deletePart(Project& project, int slot);

// Removes a bone. Its child bones and images move to its parent and stay in place; IK that
// needs it is removed. The root bone stays.
void deleteBone(Project& project, int bone);

// Moves a part to `index` in the draw order (0 is the back).
void moveInDrawOrder(Project& project, int slot, int index);

// The IK constraint that makes `bone` a hand or foot: the one whose chain ends in its parent.
int limbEndConstraint(const Rig& rig, int bone);

// True if `bone` has the two bones above it (below the root) that a hand or foot needs.
bool canBeLimbEnd(const Rig& rig, int bone);

// Makes `bone` a hand or foot: the two bones above it become an IK chain with a target at the
// hand, which is what the pose tool drags. The upper bones are turned to point at the next
// joint, without moving any image. Returns the constraint, or -1 when there are not two bones
// above it.
int markLimbEnd(Project& project, int bone);

// Removes the IK of a hand or foot and its target.
void unmarkLimbEnd(Project& project, int bone);

// Puts every IK target on the end of its chain and picks the bend the limb has now, so the
// IK holds the setup pose exactly. Rig mode calls it after each change.
void fitIkTargetsToChains(Rig& rig);

// World transforms of the setup pose, before the constraints (IK and paths).
WorldPose setupWorldWithoutIk(const Rig& rig);

// The first bone without a parent, or -1.
int rootBone(const Rig& rig);

// `base`, or `base_2`, `base_3`, ... whichever `isTaken` does not refuse first.
std::string uniqueName(const std::string& base, const std::function<bool(const std::string&)>& isTaken);

// Adds `bone` at the end of the bone list; saved poses get its setup transform.
void appendBone(Project& project, const BoneData& bone);
