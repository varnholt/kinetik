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

// Puts what the slider's animation does to bones and to the constraints that run after it onto
// `pose`: mixed in from where they are, or added.
void applySliderBones(const Rig& rig, const SliderConstraintData& slider, const SliderValue& value, Pose& pose);

// `pose` with the pictures, colours, order and bent meshes its sliders show. `world` is the solved
// pose, which says where the bones that drive them stand. Call it where parts are drawn.
Pose withSliderPictures(const Rig& rig, const Pose& pose, const WorldPose& world);

// Renews every slider's copy of the animation it plays. A rig knows no animations, so whoever
// changes animations calls this.
void syncSliders(Rig& rig, const std::vector<Animation>& animations);
