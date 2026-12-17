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
   Count
};

constexpr int bodyPartCount = static_cast<int>(BodyPart::Count);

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

   friend bool operator==(const BodyMapping&, const BodyMapping&) = default;
};

// Which of the person's sides is nearer to the camera; it drives a side-view rig's front limbs.
enum class NearSide
{
   Left,
   Right
};

// Matches bones to body parts by their names (head, torso, upper arm, forearm, thigh, shin, foot,
// with left/right or front/back), then by the hierarchy for limbs whose lower bones have other
// names. Front limbs follow the near side.
BodyMapping autoMapBody(const Rig& rig, NearSide nearSide);
