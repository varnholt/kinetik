#pragma once

#include <string>
#include <vector>

// Keyable values of a slot besides its attachment, and the values an event carries.

// A slot's colour, as in Spine: red, green and blue tint the attachment's pixels (white leaves
// them as drawn), alpha makes it transparent. Channels go from 0 to 1.
struct Color
{
   double r = 1;
   double g = 1;
   double b = 1;
   double a = 1;

   bool isWhite() const
   {
      return (r == 1.0) && (g == 1.0) && (b == 1.0) && (a == 1.0);
   }

   friend bool operator==(const Color&, const Color&) = default;
};

// The slots from back to front, by slot index. Keys always hold every slot of the rig.
using DrawOrder = std::vector<int>;

// The values an event key passes to the game. Which ones a game reads is up to the game.
struct EventValue
{
   int intValue = 0;
   double floatValue = 0;
   std::string stringValue;
   double volume = 1;   // for an event with audio
   double balance = 0;  // for an event with audio

   friend bool operator==(const EventValue&, const EventValue&) = default;
};

// Colours blend channel by channel; draw orders and events hold until the next key.
Color interpolate(const Color& a, const Color& b, double t);
DrawOrder interpolate(const DrawOrder& a, const DrawOrder& b, double t);
EventValue interpolate(const EventValue& a, const EventValue& b, double t);

// The rig's own order: slot 0 at the back.
DrawOrder setupDrawOrder(int slotCount);

// `order` with unknown or repeated slots left out and missing slots added at the front, so it
// holds every slot exactly once (a key written before a slot was added still works).
DrawOrder completeDrawOrder(const DrawOrder& order, int slotCount);

enum class DrawStep
{
   Forward,   // one place towards the front
   Backward,  // one place towards the back
   ToFront,
   ToBack
};

// `order` with `slots` moved together; they keep their order among themselves.
DrawOrder movedInDrawOrder(const DrawOrder& order, const std::vector<int>& slots, DrawStep step);

// `order` with `slot` taken out and put in at `position` (0: the back).
DrawOrder movedToPosition(const DrawOrder& order, int slot, int position);

// Where a slider stands: the frame of the animation it plays, and how much of it shows (0..1).
struct SliderValue
{
   friend bool operator==(const SliderValue&, const SliderValue&) = default;

   double frame = 0;
   double mix = 1;
};
