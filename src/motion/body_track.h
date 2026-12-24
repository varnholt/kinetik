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
   Count
};

constexpr int jointCount = static_cast<int>(Joint::Count);
// The joints every tracker knows (COCO's 17), from the nose to the ankles; the others follow them.
constexpr int mainJointCount = static_cast<int>(Joint::HeadTop);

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
