#pragma once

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
