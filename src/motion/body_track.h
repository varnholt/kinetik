#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "core/affine.h"

// A person's movement as a pose tracker sees it: body joints per video frame, in video pixels
// (x to the right, y down, as in the picture).

// The joints Kinetik works with. A tracker that finds fewer leaves the others at zero confidence.
enum class Joint
{
   Nose,
   LeftEye,
   RightEye,
   LeftEar,
   RightEar,
   LeftShoulder,
   RightShoulder,
   LeftElbow,
   RightElbow,
   LeftWrist,
   RightWrist,
   LeftHip,
   RightHip,
   LeftKnee,
   RightKnee,
   LeftAnkle,
   RightAnkle,
   HeadTop,
   Neck,
   HipCentre,
   LeftBigToe,
   RightBigToe,
   LeftSmallToe,
   RightSmallToe,
   LeftHeel,
   RightHeel,
   // Each finger from where it leaves the palm (the thumb: from its root by the wrist) to its tip,
   // as a hand tracker finds them; zero confidence when fingers are not tracked.
   LeftThumb1,
   LeftThumb2,
   LeftThumb3,
   LeftThumbTip,
   LeftIndex1,
   LeftIndex2,
   LeftIndex3,
   LeftIndexTip,
   LeftMiddle1,
   LeftMiddle2,
   LeftMiddle3,
   LeftMiddleTip,
   LeftRing1,
   LeftRing2,
   LeftRing3,
   LeftRingTip,
   LeftLittle1,
   LeftLittle2,
   LeftLittle3,
   LeftLittleTip,
   RightThumb1,
   RightThumb2,
   RightThumb3,
   RightThumbTip,
   RightIndex1,
   RightIndex2,
   RightIndex3,
   RightIndexTip,
   RightMiddle1,
   RightMiddle2,
   RightMiddle3,
   RightMiddleTip,
   RightRing1,
   RightRing2,
   RightRing3,
   RightRingTip,
   RightLittle1,
   RightLittle2,
   RightLittle3,
   RightLittleTip,
   Count
};

constexpr int jointCount = static_cast<int>(Joint::Count);
// The joints every tracker knows (COCO's 17), from the nose to the ankles; the others follow them.
constexpr int mainJointCount = static_cast<int>(Joint::HeadTop);
// The joints a body tracker finds; the fingers follow them.
constexpr int bodyJointCount = static_cast<int>(Joint::LeftThumb1);

enum class Hand
{
   Left,
   Right
};

enum class Finger
{
   Thumb,
   Index,
   Middle,
   Ring,
   Little,
   Count
};

constexpr int fingerCount = static_cast<int>(Finger::Count);
constexpr int jointsPerFinger = 4;
constexpr int fingerJointsPerHand = fingerCount * jointsPerFinger;

// A finger's joint, counted from where it leaves the palm (0) to its tip (3).
constexpr Joint fingerJoint(Hand hand, Finger finger, int index)
{
   const int handStart = bodyJointCount + ((hand == Hand::Left) ? 0 : fingerJointsPerHand);
   return static_cast<Joint>(handStart + static_cast<int>(finger) * jointsPerFinger + index);
}

constexpr Joint wristOf(Hand hand)
{
   return (hand == Hand::Left) ? Joint::LeftWrist : Joint::RightWrist;
}

constexpr Joint elbowOf(Hand hand)
{
   return (hand == Hand::Left) ? Joint::LeftElbow : Joint::RightElbow;
}

struct JointSample
{
   Vec2 position;
   double confidence = 0;  // 0: not seen, 1: sure
};

struct BodyFrame
{
   std::array<JointSample, jointCount> joints{};

   const JointSample& operator[](Joint joint) const
   {
      return joints[static_cast<size_t>(joint)];
   }

   JointSample& operator[](Joint joint)
   {
      return joints[static_cast<size_t>(joint)];
   }
};

struct BodyTrack
{
   double framesPerSecond = 30;
   int videoWidth = 0;
   int videoHeight = 0;
   std::vector<BodyFrame> frames;
   // How far the background has moved since the first frame, per frame, in video pixels: a
   // camera that pans after the person. Empty or zeros: a still camera.
   std::vector<Vec2> backgroundShift;

   // When the last frame shows, counted from the first.
   double lastSeconds() const
   {
      return frames.empty() ? 0.0 : static_cast<double>(frames.size() - 1) / framesPerSecond;
   }
};

// Below this a tracker is guessing: such joints count as not seen.
constexpr double seenConfidence = 0.3;

inline bool isSeen(const JointSample& sample)
{
   return sample.confidence >= seenConfidence;
}

// True if a hand tracker saw fingers on some frame.
bool hasFingers(const BodyTrack& track);

// The body at a moment between two video frames, joints blended linearly.
BodyFrame bodyAt(const BodyTrack& track, double seconds);

// The track as the scene saw it: each frame's joints moved back by how far the background had
// moved, so a person a panning camera kept in the middle walks across the first frame's picture.
BodyTrack inScene(const BodyTrack& track);

// True if the camera moved while filming.
bool hasCameraMoved(const BodyTrack& track);

// Lines between joints that draw a stick figure, e.g. over the video.
struct Bone2d
{
   Joint from;
   Joint to;
};

const std::vector<Bone2d>& stickFigure();
