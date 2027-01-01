#pragma once

#include <optional>
#include <set>
#include <vector>

#include "core/animation.h"

// Dopesheet editing: selecting single keys across bones and frames, and moving, copying,
// deleting and retiming them.

// The key lists an animation holds for one bone, slot, IK, path or physics constraint or event,
// and the draw order.
enum class Channel
{
   Rotate,
   Translate,
   Scale,
   Shear,
   Attachment,
   Ik,
   PathPosition,
   PathSpacing,
   PathMix,
   SliderFrame,
   SliderMix,
   TransformMix,  // the mixes of a transform constraint
   Color,
   DarkColor,  // tint black of a slot
   DrawOrder,  // one list for the whole rig: its target is always 0
   Event,
   Deform,    // pushed mesh or path points; the target is the slot, and stands for every mesh and path of it
   Sequence,  // the images of sequence pictures; the target is the slot, for every sequence of it
   // A physics setting, as in physicsProperties; the target is the physics constraint, or
   // allPhysicsConstraints for the keys of the whole skeleton.
   PhysicsInertia,
   PhysicsStrength,
   PhysicsDamping,
   PhysicsMass,
   PhysicsWind,
   PhysicsGravity,
   PhysicsMix,
   PhysicsReset  // the sway starts over from rest
};

// The channel of physicsProperties[property].
Channel physicsChannel(size_t property);

// One key: its channel, the bone, slot, constraint or event that channel belongs to, and its
// frame.
struct KeyRef
{
   Channel channel = Channel::Rotate;
   int target = -1;
   int frame = 0;

   friend auto operator<=>(const KeyRef&, const KeyRef&) = default;
};

using KeySelection = std::set<KeyRef>;

// Keys copied out of an animation, with frames counted from the first copied key.
struct KeyClipboard
{
   Animation keys;
};

bool isBoneChannel(Channel channel);

// Every key of the animation, sorted by channel, target and frame.
std::vector<KeyRef> allKeys(const Animation& animation);

// The keys on one frame: a column of the dopesheet.
KeySelection keysOnFrame(const Animation& animation, int frame);

// The keys of `selection` that still exist (undo or other edits may have removed some).
KeySelection existingKeys(const Animation& animation, const KeySelection& selection);

// Every key of the channels that hold a selected key: the whole rows of the selection.
KeySelection keysOfSelectedChannels(const Animation& animation, const KeySelection& selection);

// Moves the selected keys by `frameOffset` frames, keeping their spacing. Keys they land on are
// replaced. Returns the moved keys.
// In a looping animation keys pass the loop end and come back in at the start (and the other
// way round), so a cycle can be offset without rebuilding it. A closed loop stays closed: its
// first and last frame keep the same pose, with a key at frame 0 added where the shift leaves
// none. Otherwise keys stop at frame 0 and at the loop end.
KeySelection moveSelectedKeys(Animation& animation, const KeySelection& selection, int frameOffset);

// Stretches (factor > 1) or squashes (factor < 1) the timing of the selected keys around
// `pivotFrame`. Keys that land on the same frame merge. Returns the retimed keys.
KeySelection scaleKeyTiming(Animation& animation, const KeySelection& selection, int pivotFrame, double factor);

void deleteKeys(Animation& animation, const KeySelection& selection);

void setEasing(Animation& animation, const KeySelection& selection, const Curve& curve);
// The easing every selected key has, or nothing when they differ or none is selected.
std::optional<Curve> sharedEasing(const Animation& animation, const KeySelection& selection);

KeyClipboard copyKeys(const Animation& animation, const KeySelection& selection);

// Pastes the copied keys so the first one lands on `frame`; keys past the loop end are left
// out. Keys copied from a single bone go onto `ontoBone` when it is given. Returns the pasted keys.
KeySelection pasteKeys(Animation& animation, const KeyClipboard& clipboard, int frame, std::optional<int> ontoBone);
