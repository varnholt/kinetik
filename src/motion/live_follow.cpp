#include "motion/live_follow.h"

#include <algorithm>
#include <span>
#include <utility>

#include "motion/body_mapping.h"
#include "motion/body_measures.h"

namespace
{
// Long enough to measure arms and legs in a few poses, short enough to follow a person who
// steps closer.
constexpr double rememberedSeconds = 3.0;
// The rate a clip of remembered bodies counts as when they are too few to tell.
constexpr double usualFramesPerSecond = 30.0;
// A person is in the picture when the tracker sees this many of the joints from the nose to the
// ankles: enough for a head and shoulders, or for an arm. An empty room shows none.
constexpr int personJointCount = 5;

bool showsPerson(const BodyFrame& body)
{
   const auto main = std::span(body.joints).first(mainJointCount);
   return std::ranges::count_if(main, [](const JointSample& joint) { return isSeen(joint); }) >= personJointCount;
}

struct PartGroup
{
   bool FollowedParts::*isFollowed;
   std::vector<BodyPart> parts;
};

const std::vector<PartGroup>& partGroups()
{
   static const std::vector<PartGroup> groups{
      {&FollowedParts::head, {BodyPart::Head}},
      {&FollowedParts::body, {BodyPart::Hips, BodyPart::Torso}},
      {&FollowedParts::arms, {BodyPart::LeftUpperArm, BodyPart::LeftForearm, BodyPart::RightUpperArm, BodyPart::RightForearm}},
      {&FollowedParts::legs,
       {BodyPart::LeftThigh, BodyPart::LeftShin, BodyPart::RightThigh, BodyPart::RightShin, BodyPart::LeftFoot, BodyPart::RightFoot}},
   };
   return groups;
}

BodyMapping followedMapping(BodyMapping mapping, const FollowedParts& parts, bool areFeetSeen)
{
   for (const PartGroup& group : partGroups())
   {
      if (!(parts.*group.isFollowed))
      {
         for (const BodyPart part : group.parts)
         {
            mapping[part] = unmapped;
         }
      }
   }
   if (!areFeetSeen)
   {
      mapping[BodyPart::Hips] = unmapped;
   }
   return mapping;
}
}  // namespace

void LiveFollower::addBody(const BodyFrame& body, double seconds)
{
   _recent.push_back({body, seconds});
   _isPersonSeen = showsPerson(body);
   while ((_recent.size() > 1) && ((seconds - _recent.front().seconds) > rememberedSeconds))
   {
      _recent.pop_front();
   }
}

void LiveFollower::plan(const Rig& rig, const FollowedParts& parts, bool rigFacesRight)
{
   if (_recent.empty())
   {
      _plan.reset();
      return;
   }
   BodyTrack track;
   for (const TimedBody& recent : _recent)
   {
      track.frames.push_back(recent.body);
   }
   const double span = _recent.back().seconds - _recent.front().seconds;
   track.framesPerSecond = (span > 0) ? static_cast<double>(_recent.size() - 1) / span : usualFramesPerSecond;
   const BodyMeasures measures = measureBody(track);
   const bool areFeetSeen = (measures.thigh > 0) && (measures.shin > 0);
   RetargetSettings settings;
   settings.rigFacesRight = rigFacesRight;
   // travel is taken out by follow(), which keeps the hips over the place the person stood
   settings.keepsTravel = true;
   settings.endSeconds = track.lastSeconds();
   _plan = planRetarget(rig, followedMapping(autoMapBody(rig, nearSideOf(measures)), parts, areFeetSeen), track, settings);
   // limbs that stopped following keep the bend of the base pose again
   std::erase_if(
      _bendPositive, [&](const auto& entry) { return std::ranges::find(_plan->ikConstraints, entry.first) == _plan->ikConstraints.end(); }
   );
}

bool LiveFollower::canFollow() const
{
   return _isPersonSeen && _plan && !followedBones().empty();
}

Pose LiveFollower::follow(const Rig& rig, const BodyFrame& body, const Pose& base)
{
   if (!_plan)
   {
      return base;
   }
   BodyFrame inPlace = body;
   if (isJointSeen(body, Joint::HipCentre))
   {
      const double sideways = _plan->travelStart - jointPosition(body, Joint::HipCentre).x;
      for (JointSample& joint : inPlace.joints)
      {
         joint.position.x += sideways;
      }
   }
   Pose start = base;
   for (const auto& [constraint, isPositive] : _bendPositive)
   {
      start.ik[static_cast<size_t>(constraint)].bendPositive = isPositive;
   }
   Pose pose = retargetOnto(rig, *_plan, inPlace, 0, std::move(start));
   for (const int constraint : _plan->ikConstraints)
   {
      _bendPositive[constraint] = pose.ik[static_cast<size_t>(constraint)].bendPositive;
   }
   return pose;
}

std::vector<int> LiveFollower::followedBones() const
{
   if (!_plan)
   {
      return {};
   }
   std::vector<int> bones = _plan->turnedBones;
   bones.insert(bones.end(), _plan->movedBones.begin(), _plan->movedBones.end());
   return bones;
}

std::vector<int> LiveFollower::followedConstraints() const
{
   return _plan ? _plan->ikConstraints : std::vector<int>{};
}
