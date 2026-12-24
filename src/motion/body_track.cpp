#include "motion/body_track.h"

#include <algorithm>
#include <cmath>
#include <span>

BodyFrame bodyAt(const BodyTrack& track, double seconds)
{
   if (track.frames.empty())
   {
      return {};
   }
   const double position = std::clamp(seconds * track.framesPerSecond, 0.0, static_cast<double>(track.frames.size() - 1));
   const size_t first = static_cast<size_t>(std::floor(position));
   const size_t second = std::min(first + 1, track.frames.size() - 1);
   const double t = position - static_cast<double>(first);
   BodyFrame body;
   for (int j = 0; j < jointCount; ++j)
   {
      const JointSample& a = track.frames[first].joints[j];
      const JointSample& b = track.frames[second].joints[j];
      body.joints[j] = {a.position + (b.position - a.position) * t, a.confidence + (b.confidence - a.confidence) * t};
   }
   return body;
}

BodyTrack inScene(const BodyTrack& track)
{
   BodyTrack scene = track;
   scene.backgroundShift.clear();
   for (size_t i = 0; i < std::min(scene.frames.size(), track.backgroundShift.size()); ++i)
   {
      for (JointSample& joint : scene.frames[i].joints)
      {
         joint.position = joint.position - track.backgroundShift[i];
      }
   }
   return scene;
}

bool hasCameraMoved(const BodyTrack& track)
{
   return std::ranges::any_of(track.backgroundShift, [](Vec2 shift) { return shift != Vec2{}; });
}

namespace
{
// Each finger from the wrist to its tip.
void addFingerLines(std::vector<Bone2d>& lines)
{
   for (const Hand hand : {Hand::Left, Hand::Right})
   {
      for (int finger = 0; finger < fingerCount; ++finger)
      {
         Joint from = wristOf(hand);
         for (int index = 0; index < jointsPerFinger; ++index)
         {
            const Joint to = fingerJoint(hand, static_cast<Finger>(finger), index);
            lines.push_back({from, to});
            from = to;
         }
      }
   }
}
}  // namespace

bool hasFingers(const BodyTrack& track)
{
   return std::ranges::any_of(
      track.frames, [](const BodyFrame& body) { return std::ranges::any_of(std::span(body.joints).subspan(bodyJointCount), isSeen); }
   );
}

const std::vector<Bone2d>& stickFigure()
{
   static const std::vector<Bone2d> lines = []
   {
      std::vector<Bone2d> body = {
         {Joint::HeadTop, Joint::Neck},
         {Joint::Neck, Joint::HipCentre},
         {Joint::LeftShoulder, Joint::RightShoulder},
         {Joint::LeftShoulder, Joint::LeftElbow},
         {Joint::LeftElbow, Joint::LeftWrist},
         {Joint::RightShoulder, Joint::RightElbow},
         {Joint::RightElbow, Joint::RightWrist},
         {Joint::LeftHip, Joint::RightHip},
         {Joint::LeftHip, Joint::LeftKnee},
         {Joint::LeftKnee, Joint::LeftAnkle},
         {Joint::RightHip, Joint::RightKnee},
         {Joint::RightKnee, Joint::RightAnkle},
         {Joint::LeftHeel, Joint::LeftBigToe},
         {Joint::RightHeel, Joint::RightBigToe},
      };
      addFingerLines(body);
      return body;
   }();
   return lines;
}
