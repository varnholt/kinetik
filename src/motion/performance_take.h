#pragma once

#include <map>

#include "core/animation.h"
#include "core/pose.h"
#include "core/rig.h"

// Acting out: the artist drags bones while the animation plays, and the movement becomes keys.
// A take is one pass over the animation; it holds what the dragged bones did on each frame.

struct PerformanceTake
{
   std::map<int, std::map<int, BoneLocal>> bones;  // by bone, then by frame: the local transform held
   std::map<int, std::map<int, IkValue>> ik;       // by IK constraint, then by frame: its setting held

   bool isEmpty() const
   {
      return bones.empty() && ik.empty();
   }

   // Remembers the local transform of each of `draggedBones` in `pose` on `frame`, and the
   // settings of `ikConstraints` (which way the elbows and knees bend).
   void capture(int frame, const Pose& pose, const std::vector<int>& draggedBones, const std::vector<int>& ikConstraints = {});
};

// How a take is cleaned up before it becomes keys.
struct TakeCleanup
{
   double detail = 0.5;     // 0: as few keys as possible, 1: every wiggle kept
   double smoothing = 0.5;  // 0: the movement as dragged, 1: hand jitter strongly smoothed away
};

// Writes `take` into `animation`. Only the channels the take changed get keys (a bone that was
// only turned keeps its move keys), and only between the first and the last frame the bone was
// held: keys there are replaced, keys outside stay. The movement is smoothed, then reduced to the
// fewest keys that stay within the tolerance of `cleanup.detail`; IK settings get held keys where
// they change. A take that covers every frame of a loop also closes the loop. Returns the number
// of keys written.
int writeTake(const Rig& rig, Animation& animation, const PerformanceTake& take, const TakeCleanup& cleanup);

// The largest distance a recorded position may stray from the keys, in rig units, for the
// rotation tolerance `degrees` (what such a turn moves the end of an arm).
double positionTolerance(double degrees);
