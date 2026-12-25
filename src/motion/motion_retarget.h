#pragma once

#include <array>
#include <vector>

#include "core/pose.h"
#include "core/rig.h"
#include "motion/body_mapping.h"
#include "motion/body_measures.h"
#include "motion/body_track.h"

// Puts a rig into the pose of a filmed person, frame by frame: the mapped bones turn like the
// body parts, hands and feet on IK chains are placed by their IK targets, and the hips carry the
// body up, down and (optionally) along. Hand and finger bones turn where the fingers were tracked.

enum class Facing
{
   Auto,      // turns the person to the rig's drawn direction
   AsFilmed,  // keeps the video's direction
   Mirrored   // flips the video
};

struct RetargetSettings
{
   Facing facing = Facing::Auto;
   bool keepsTravel = false;  // the hips follow the person across the picture, else stay in place
   bool rigFacesRight = true;
   double startSeconds = 0;  // the part of the clip in use
   double endSeconds = 0;
};

// An arm or leg whose hand or foot an IK constraint places.
struct IkLimb
{
   int constraint = -1;
   BodyPart upper = BodyPart::LeftUpperArm;
   BodyPart lower = BodyPart::LeftForearm;
   double rigLength = 0;     // both bones, in rig pixels
   double personLength = 0;  // both segments, in video pixels
   Vec2 restReach;           // from the shoulder or hip to the hand or foot target, as drawn in the setup pose
};

// What stays the same for every frame of a clip, worked out once.
struct RetargetPlan
{
   BodyMapping mapping;
   BodyMeasures measures;
   bool isMirrored = false;
   bool keepsTravel = false;
   bool rigFacesRight = true;
   double startSeconds = 0;
   double endSeconds = 0;
   double scale = 1;       // rig pixels per video pixel
   double bodyLength = 1;  // the rig's legs, else torso, in rig pixels: the yardstick for tolerances
   Vec2 hipsSetupWorld;
   Vec2 hipJointOffset;  // from where the thighs start to the hips bone, in the setup pose
   double rigAnkleHeight = 0;
   double travelStart = 0;  // the hip centre's video x where the clip starts
   double travelStartSeconds = 0;
   double travelSlope = 0;                           // its average drift per second, removed when the person stays in place
   std::array<double, bodyPartCount> restOffsets{};  // drawn tilt against the part's rest direction
   std::vector<IkLimb> ikLimbs;
   std::vector<int> turnedBones;           // keyed by rotation
   std::vector<BodyPart> turnedHandParts;  // hands and fingers, when the track has fingers
   std::vector<int> movedBones;            // keyed by position: the hips and IK targets
   std::vector<int> ikConstraints;
   // Body joints the tracker saw somewhere in the clip (fingers are not counted). Where it lost one
   // for a while, the steadied track fills its place from the frames around, and that still drives
   // the rig.
   std::array<bool, jointCount> isSeenInClip{};
};

// The side of the person nearer to the camera, from the way they face.
NearSide nearSideOf(const BodyMeasures& measures);

RetargetPlan planRetarget(const Rig& rig, const BodyMapping& mapping, const BodyTrack& track, const RetargetSettings& settings);

// The rig's pose for the body at `seconds` into the clip. `previous` is the pose of the frame
// before (or the setup pose): elbows and knees keep their bend while an arm or leg is straight.
Pose retargetPose(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, double seconds, const Pose& previous);

// The same over `base` instead of the setup pose: the bones the plan drives take the body's pose
// where its joints are seen; every other bone, and the elbows and knees while an arm or leg is
// straight, keep the base pose.
Pose retargetOnto(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, double seconds, Pose base);
