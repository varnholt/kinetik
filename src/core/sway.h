#pragma once

#include <functional>
#include <vector>

#include "core/animation.h"
#include "core/rig.h"

// Setting up follow-through the artist's way: one click on a hair strand, scarf, tail or ear makes
// every bone of it sway, a few named styles set it up, and plain sliders tune it. Underneath it is
// one Spine physics constraint per bone.

// A named way of swaying: the settings and what kind of sway the bones take.
struct SwayStyle
{
   const char* label;
   const char* tip;
   PhysicsValue value;
   double rotate = 1;  // how much the bones turn (0..1)
   double scaleX = 0;  // how much they stretch along their length (0..1)
};

// Soft hair, Stiff cloth, Heavy chain, Bouncy; the first is what a new sway gets.
const std::vector<SwayStyle>& swayStyles();

// The style `data` has, or -1 when its settings were tuned away from every style.
int styleOf(const PhysicsConstraintData& data);

// What the sliders of a sway change, in plain terms.
enum class SwayFeel
{
   Stiffness,
   Settling,
   Weight,
   Wind,
   Gravity
};

// A slider with plain words at its ends instead of numbers.
struct SwaySlider
{
   SwayFeel feel;
   const char* label;
   const char* leastWord;  // shown at the slider's left end
   const char* mostWord;   // and at its right end
   const char* tip;
};

// Floppy - stiff, settles fast - slow, light - heavy, wind and gravity.
const std::vector<SwaySlider>& swaySliders();

// Where the slider of `feel` stands for `value` (0..1).
double feelPosition(const PhysicsValue& value, SwayFeel feel);

// Moves the slider of `feel` to `position` (0..1); the other sliders stay where they are, so a
// stiffer sway still settles after as many swings. Even at "settles slow" a long strand calms
// down from root to tip rather than whipping up.
void setFeel(PhysicsValue& value, SwayFeel feel, double position);

// The bones from `bone` down that can sway: those with a length that IK does not drive.
std::vector<int> swayableBones(const Rig& rig, int bone);

// The physics constraints of `bone` and the bones below it, in rig order.
std::vector<int> swayConstraintsFrom(const Rig& rig, int bone);

// The first swaying bone of each strand below `bone`: those that sway while their parent does not
// (e.g. each whisker of a head), in rig order.
std::vector<int> swayingStrandsBelow(const Rig& rig, int bone);

// Makes `bone` and every swayable bone below it sway in `style`'s way; bones that already sway
// take the style. Returns how many bones sway now.
int makeSway(Rig& rig, int bone, const SwayStyle& style);

// Gives the sway of `bone` and the bones below it `style`'s settings, keeping wind and gravity.
void applySwayStyle(Rig& rig, int bone, const SwayStyle& style);

// Removes the physics constraints `shouldRemove` picks; the animations' keys of the others follow.
void removePhysicsConstraints(
   Rig& rig,
   std::vector<Animation>& animations,
   const std::function<bool(const PhysicsConstraintData&)>& shouldRemove
);

// Stops `bone` and the bones below it from swaying.
void removeSway(Rig& rig, std::vector<Animation>& animations, int bone);
