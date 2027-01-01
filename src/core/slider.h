#pragma once

#include <vector>

#include "core/affine.h"
#include "core/pose.h"
#include "core/rig.h"

// The frame of its animation a slider shows, as in Spine: a looped one starts over past the end, any
// other never goes before the start.
double sliderFrame(const SliderConstraintData& slider, double frame);

// The frame the bone that drives `slider` asks for, before looping.
double drivenFrame(const SliderConstraintData& slider, const Affine& sourceWorld, const BoneLocal& sourceLocal);

// Puts what the slider's animation does to bones onto `pose`: mixed in from where they are, or added.
void applySliderBones(const Rig& rig, const SliderConstraintData& slider, const SliderValue& value, Pose& pose);

// Renews every slider's copy of the animation it plays. A rig knows no animations, so whoever
// changes animations calls this.
void syncSliders(Rig& rig, const std::vector<Animation>& animations);
