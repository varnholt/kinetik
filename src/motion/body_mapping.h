#pragma once

#include <array>
#include <cstddef>
#include <string>

#include "core/rig.h"
#include "motion/body_track.h"

// Which bone of a rig follows which part of the filmed body.

enum class BodyPart
{
   Hips,  // carries the whole body: moves, never turns
   Torso,
   Head,
   LeftUpperArm,
   LeftForearm,
   RightUpperArm,
   RightForearm,
   LeftThigh,
   LeftShin,
   RightThigh,
   RightShin,
   LeftFoot,
   RightFoot,
   // The hands, from the wrist to the middle finger's knuckle, and each finger's three segments
   // from the palm out. They follow the video only where the fingers were tracked.
   LeftHand,
   RightHand,
   LeftThumb1,
   LeftThumb2,
   LeftThumb3,
   LeftIndex1,
   LeftIndex2,
   LeftIndex3,
   LeftMiddle1,
   LeftMiddle2,
   LeftMiddle3,
   LeftRing1,
   LeftRing2,
   LeftRing3,
   LeftLittle1,
   LeftLittle2,
   LeftLittle3,
   RightThumb1,
   RightThumb2,
   RightThumb3,
   RightIndex1,
   RightIndex2,
   RightIndex3,
   RightMiddle1,
   RightMiddle2,
   RightMiddle3,
   RightRing1,
   RightRing2,
   RightRing3,
   RightLittle1,
   RightLittle2,
   RightLittle3,
   Count
};

constexpr int bodyPartCount = static_cast<int>(BodyPart::Count);
constexpr int segmentsPerFinger = jointsPerFinger - 1;

constexpr BodyPart handPart(Hand hand)
{
   return (hand == Hand::Left) ? BodyPart::LeftHand : BodyPart::RightHand;
}

// A finger's segment, counted from the palm (0) out.
constexpr BodyPart fingerPart(Hand hand, Finger finger, int segment)
{
   const int handStart = static_cast<int>(BodyPart::LeftThumb1) + ((hand == Hand::Left) ? 0 : fingerCount * segmentsPerFinger);
   return static_cast<BodyPart>(handStart + static_cast<int>(finger) * segmentsPerFinger + segment);
}

// True for the hands and fingers, which only a finger track moves.
constexpr bool isHandPart(BodyPart part)
{
   return static_cast<int>(part) >= static_cast<int>(BodyPart::LeftHand);
}

// How a bone's drawn direction relates to the body part when the person stands straight.
enum class RestDirection
{
   AlongBone,  // the bone runs from joint to joint (limbs): it points where the part points
   Up,         // torso and head stand upright; the bone keeps its drawn tilt against that
   Forward     // feet point forward; the bone keeps its drawn tilt against that
};

struct BodyPartInfo
{
   const char* label;
   Joint from;  // the part runs from this joint ...
   Joint to;    // ... to this one
   RestDirection rest;
};

const BodyPartInfo& bodyPartInfo(BodyPart part);

constexpr int unmapped = -1;

struct BodyMapping
{
   std::array<int, bodyPartCount> bones;

   BodyMapping()
   {
      bones.fill(unmapped);
   }

   int& operator[](BodyPart part)
   {
      return bones[static_cast<size_t>(part)];
   }

   int operator[](BodyPart part) const
   {
      return bones[static_cast<size_t>(part)];
   }

   int mappedCount() const;

   // True if a hand or a finger has a bone: then tracking the fingers pays off.
   bool mapsHands() const;

   friend bool operator==(const BodyMapping&, const BodyMapping&) = default;
};

// Which of the person's sides is nearer to the camera; it drives a side-view rig's front limbs.
enum class NearSide
{
   Left,
   Right
};

// Matches bones to body parts by their names (head, torso, upper arm, forearm, hand, thigh, shin,
// foot, with left/right or front/back), then by the hierarchy for limbs whose lower bones have other
// names. Front limbs follow the near side. A finger (thumb, index, middle, ring, little or pinky)
// belongs to the hand or arm it hangs from, and its child bones are its further segments.
BodyMapping autoMapBody(const Rig& rig, NearSide nearSide);
