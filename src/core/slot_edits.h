#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "core/project.h"

// Changes to the rig's slots that keep every animation and saved pose pointing at the right
// slots: slot indices are positions in the setup draw order, so adding, removing or reordering
// slots renumbers them everywhere.

// Adds `slot` in front of all others and returns its index.
int addSlot(Project& project, const SlotData& slot);

// Adds `slot` at `index` of the setup draw order, so the slots from there on move one up.
void insertSlot(Project& project, int index, const SlotData& slot);

void removeSlot(Project& project, int slot);

// Makes `order` (every slot, back to front) the setup draw order. Animations keep how they look:
// their draw order keys name the same slots as before.
void reorderSlots(Project& project, const DrawOrder& order);

// The slots that hang on `bone`, back to front in the setup order.
std::vector<int> slotsOfBone(const Rig& rig, int bone);

// The slots whose image the artist keys in Properties: every slot that swaps between several
// images, and every slot of `selectedBone` with an image, such as a muzzle flash shown for a few
// frames. Hitboxes and masks are switched on and off in their own sections.
std::vector<int> slotsToKeyAttachments(const Rig& rig, int selectedBone);

// True if `frame` holds a key of `target`'s timeline (a slot's colour or attachment).
template <typename Value>
bool hasKeyOn(const std::map<int, Keys<Value>>& timelines, int target, int frame)
{
   const auto timeline = timelines.find(target);
   return (timeline != timelines.end()) && (std::ranges::find(timeline->second, frame, &Key<Value>::frame) != timeline->second.end());
}
