#pragma once

#include <string>
#include <vector>

#include "core/project.h"

// Adding, removing and renumbering sliders, with their keys and saved poses.

// Adds a slider that plays `animation`, standing on its first frame. Returns it.
int addSlider(Project& project, const std::string& animation);

void removeSlider(Project& project, int slider);

// Before an animation is deleted: a slider cannot play what is gone.
void removeSlidersOf(Project& project, const std::string& animation);

// Before `bone` is deleted: the sliders it drives stay where they are, set by hand from then on.
void detachSlidersFromBone(Project& project, int bone);

// After the bones were renumbered (`newIndex[old]`, -1 for removed ones).
void renumberSliderBones(Rig& rig, const std::vector<int>& newIndex);

// Lets `bone` drive the slider, or nothing (-1). `property` runs the whole animation: over a quarter
// turn, a hundred pixels or a doubled scale, from where the bone stands in the setup pose.
void driveSlider(SliderConstraintData& slider, const Rig& rig, int bone, BoneProperty property);
