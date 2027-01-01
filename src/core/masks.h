#pragma once

#include <string>
#include <vector>

#include "core/placed_outline.h"
#include "core/pose.h"
#include "core/project.h"

// Making and changing masks (Spine's clipping attachments; clipping.h cuts the parts with them).
// Each new one sits in a slot of its own, right behind the first part it cuts, and cuts the parts
// from there up to its end slot.

// The masks the pose's slots show, in draw order.
std::vector<PlacedOutline> visibleMasks(const Rig& rig, const Pose& pose, const WorldPose& world);

// Adds a mask on `bone`, shown from the setup pose on, around the bone's picture. It cuts the
// pictures of the bone, or of the bones below it when it has none. Returns its slot.
int addMask(Project& project, int bone);

// Removes the mask `name` of `slot`; the slot goes too when it holds nothing else.
void removeMask(Project& project, int slot, const std::string& name);

// Renames a mask, with its keys, and its slot when it carries the mask's name. False when the
// name is empty or taken.
bool renameMask(Project& project, int slot, const std::string& name, const std::string& newName);

// The parts a mask cuts in the setup draw order, or -1 when it cuts none.
struct MaskedParts
{
   int first = -1;
   int last = -1;
};

MaskedParts partsCutBy(const Rig& rig, int slot, const ClippingAttachment& mask);

// Chooses the parts a mask cuts, from `first` to `last` in the setup draw order (swapped when they
// are the other way round): the mask's slot moves right behind `first`. Returns its new slot.
int setMaskedParts(Project& project, int slot, const std::string& name, int first, int last);

// Corners in rig space on `world`. A corner keeps the bones it follows; a new one follows those of
// the corner before it.
void moveMaskCorner(ClippingAttachment& mask, const WorldPose& world, int corner, Vec2 target);
void insertMaskCorner(ClippingAttachment& mask, const WorldPose& world, int cornerBefore, Vec2 at);

// Whether `slot` holds pictures, the parts a mask can cut.
bool isPictureSlot(const Rig& rig, int slot);
