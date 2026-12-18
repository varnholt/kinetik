#pragma once

#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "core/pose.h"
#include "core/rig.h"
#include "motion/body_track.h"
#include "motion/motion_retarget.h"

// The character copying the person in front of the camera: the live counterpart of retargeting a
// clip. The person is measured over the last few seconds, so they may step closer or turn.

// Which parts of the character follow the person.
struct FollowedParts
{
   bool head = true;
   bool body = true;  // hips and torso
   bool arms = true;
   bool legs = true;
};

class LiveFollower
{
public:
   // Remembers a tracked body; bodies older than a few seconds are forgotten.
   void addBody(const BodyFrame& body, double seconds);

   // Measures the person over the remembered bodies and works out which bones follow which body
   // part. Hips follow only when the feet are in the picture: they stand on them. A recording
   // keeps one plan from its start to its end.
   void plan(const Rig& rig, const FollowedParts& parts, bool rigFacesRight);

   // True while the camera sees a person and a plan lets at least one bone follow them.
   bool canFollow() const;

   // The rig's pose for `body`: the followed bones copy the person, every other bone keeps `base`.
   // The character stays in place: stepping sideways does not carry it along.
   Pose follow(const Rig& rig, const BodyFrame& body, const Pose& base);

   // The bones and IK constraints that copy the person.
   std::vector<int> followedBones() const;
   std::vector<int> followedConstraints() const;

private:
   struct TimedBody
   {
      BodyFrame body;
      double seconds = 0;
   };

   std::deque<TimedBody> _recent;
   bool _isPersonSeen = false;  // on the newest body
   std::optional<RetargetPlan> _plan;
   std::map<int, bool> _bendPositive;  // by IK constraint, as the last followed pose had them
};
