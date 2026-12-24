#pragma once

#include <optional>

#include "motion/body_track.h"

// Where a hand tracker should look for a hand. A body tracker finds the elbow and the wrist but
// not the hand: the hand lies beyond the wrist, along the forearm, about as long as the forearm
// is from the wrist to the tip of the middle finger and pointing any way from there.
struct HandCrop
{
   Vec2 centre;
   double side = 0;  // a square, in video pixels
};

// The square around the hand, or nothing when the elbow or the wrist was not seen.
std::optional<HandCrop> handCrop(const BodyFrame& body, Hand hand);
