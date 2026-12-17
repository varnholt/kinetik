#include "motion/body_measures.h"

#include <algorithm>
#include <cmath>

namespace
{
// Below this (foot length or nose offset per torso length) the person faces the camera.
constexpr double sidewaysFacing = 0.08;
// The share of frames in which the feet are higher than the floor (jumps, steps).
constexpr double floorPercentile = 0.9;

struct Fallback
{
   Joint joint;
   Joint first;
   Joint second;
};

// Joints the tracker may miss but that sit between two others.
constexpr Fallback fallbacks[] = {
   {Joint::Neck, Joint::LeftShoulder, Joint::RightShoulder},
   {Joint::HipCentre, Joint::LeftHip, Joint::RightHip},
};

const Fallback* fallbackFor(Joint joint)
{
   const auto it = std::ranges::find(fallbacks, joint, &Fallback::joint);
   return (it == std::end(fallbacks)) ? nullptr : &*it;
}

double segmentLength(const BodyFrame& body, Joint a, Joint b)
{
   return lengthOf(jointPosition(body, b) - jointPosition(body, a));
}

// The length of a segment on both sides of the body, over all frames where it was seen.
double medianLength(const BodyTrack& track, Joint leftA, Joint leftB, Joint rightA, Joint rightB)
{
   std::vector<double> lengths;
   for (const BodyFrame& body : track.frames)
   {
      if (isJointSeen(body, leftA) && isJointSeen(body, leftB))
      {
         lengths.push_back(segmentLength(body, leftA, leftB));
      }
      if (isJointSeen(body, rightA) && isJointSeen(body, rightB))
      {
         lengths.push_back(segmentLength(body, rightA, rightB));
      }
   }
   return median(lengths);
}

double percentile(std::vector<double> values, double share)
{
   if (values.empty())
   {
      return 0;
   }
   std::ranges::sort(values);
   const size_t index = std::min(values.size() - 1, static_cast<size_t>(share * static_cast<double>(values.size())));
   return values[index];
}

double measureAnkleFloor(const BodyTrack& track)
{
   std::vector<double> lowest;
   for (const BodyFrame& body : track.frames)
   {
      double y = 0;
      bool isFound = false;
      for (const Joint ankle : {Joint::LeftAnkle, Joint::RightAnkle})
      {
         if (isJointSeen(body, ankle))
         {
            y = isFound ? std::max(y, body[ankle].position.y) : body[ankle].position.y;
            isFound = true;
         }
      }
      if (isFound)
      {
         lowest.push_back(y);
      }
   }
   return percentile(lowest, floorPercentile);
}

// Toes ahead of heels and the nose ahead of the ears tell which way the person looks.
double measureFacing(const BodyTrack& track, double torso)
{
   double sum = 0;
   int count = 0;
   auto add = [&](const BodyFrame& body, Joint back, Joint front)
   {
      if (isJointSeen(body, back) && isJointSeen(body, front))
      {
         sum += (body[front].position.x - body[back].position.x) / torso;
         ++count;
      }
   };
   for (const BodyFrame& body : track.frames)
   {
      add(body, Joint::LeftHeel, Joint::LeftBigToe);
      add(body, Joint::RightHeel, Joint::RightBigToe);
      add(body, Joint::LeftEar, Joint::Nose);
      add(body, Joint::RightEar, Joint::Nose);
   }
   return (count == 0) ? 0.0 : sum / count;
}
}  // namespace

double median(std::vector<double> values)
{
   if (values.empty())
   {
      return 0;
   }
   const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
   std::ranges::nth_element(values, middle);
   return *middle;
}

bool isJointSeen(const BodyFrame& body, Joint joint)
{
   if (isSeen(body[joint]))
   {
      return true;
   }
   const Fallback* fallback = fallbackFor(joint);
   return (fallback != nullptr) && isSeen(body[fallback->first]) && isSeen(body[fallback->second]);
}

Vec2 jointPosition(const BodyFrame& body, Joint joint)
{
   const Fallback* fallback = fallbackFor(joint);
   if (isSeen(body[joint]) || (fallback == nullptr))
   {
      return body[joint].position;
   }
   return (body[fallback->first].position + body[fallback->second].position) * 0.5;
}

BodyMeasures measureBody(const BodyTrack& track)
{
   BodyMeasures measures;
   std::vector<double> torsos;
   for (const BodyFrame& body : track.frames)
   {
      if (isJointSeen(body, Joint::Neck) && isJointSeen(body, Joint::HipCentre))
      {
         torsos.push_back(segmentLength(body, Joint::HipCentre, Joint::Neck));
      }
   }
   measures.torso = median(torsos);
   measures.upperArm = medianLength(track, Joint::LeftShoulder, Joint::LeftElbow, Joint::RightShoulder, Joint::RightElbow);
   measures.forearm = medianLength(track, Joint::LeftElbow, Joint::LeftWrist, Joint::RightElbow, Joint::RightWrist);
   measures.thigh = medianLength(track, Joint::LeftHip, Joint::LeftKnee, Joint::RightHip, Joint::RightKnee);
   measures.shin = medianLength(track, Joint::LeftKnee, Joint::LeftAnkle, Joint::RightKnee, Joint::RightAnkle);
   measures.ankleFloor = measureAnkleFloor(track);
   measures.facing = (measures.torso > 0) ? measureFacing(track, measures.torso) : 0.0;
   return measures;
}

bool facesSideways(const BodyMeasures& measures)
{
   return std::abs(measures.facing) >= sidewaysFacing;
}
