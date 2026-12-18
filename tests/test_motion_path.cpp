// Tests for motion paths: the arc a bone's tip travels, and editing the animation by moving its
// points.

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "check.h"
#include "core/motion_path.h"
#include "core/physics.h"

namespace
{
constexpr int upperArm = 1;
constexpr int forearm = 2;
constexpr int shin = 2;
constexpr double reachTolerance = 0.5;

double distance(Vec2 a, Vec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

Rig makeArmRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"upper_arm", 0, {0, 100}, -60, {1, 1}, 50, ""});
   rig.bones.push_back({"forearm", 1, {50, 0}, 20, {1, 1}, 40, ""});
   return rig;
}

// A leg whose foot is moved by an IK target.
Rig makeIkLegRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"thigh", 0, {0, 100}, -100, {1, 1}, 50, ""});
   rig.bones.push_back({"shin", 1, {50, 0}, 30, {1, 1}, 50, ""});
   rig.bones.push_back({"ik_foot", 0, {}, 0, {1, 1}, 0, ""});
   rig.bones[3].position = solveWorld(rig, setupPose(rig)).tip(shin, 50);
   rig.ikConstraints.push_back({.name = "leg_ik", .bones = {1, 2}, .target = 3, .setup = {.bendPositive = true}});
   return rig;
}

// The arm swings fast at first and slowly at the end: the spacing is uneven.
Animation makeSwing()
{
   Animation swing;
   swing.name = "swing";
   swing.frameCount = 11;
   setKey(swing.bones[upperArm].rotate, 0, 0.0);
   setKey(swing.bones[upperArm].rotate, 2, 70.0);
   setKey(swing.bones[upperArm].rotate, 10, 90.0);
   return swing;
}

Vec2 tipOn(const Rig& rig, const Animation& animation, int frame, int bone)
{
   return trackedPoint(rig, solveWorld(rig, samplePose(rig, animation, frame)), bone);
}

void testTrailFollowsPoses(const Check& check)
{
   const Rig rig = makeArmRig();
   const Animation swing = makeSwing();
   const std::vector<Vec2> trail = motionTrail(rig, framePoses(rig, swing), forearm);
   check(static_cast<int>(trail.size()) == swing.frameCount, "the motion path has a dot per frame");
   bool matches = true;
   for (int f = 0; f < swing.frameCount; ++f)
   {
      matches = matches && (distance(trail[f], tipOn(rig, swing, f, forearm)) < 1e-6);
   }
   check(matches, "each dot of the motion path is the bone's tip on that frame");
   check(keyedPathFrames(rig, swing, forearm) == std::set<int>{0, 2, 10}, "the keys of the parent mark the forearm's path");
}

void testMovingKeyedPoint(const Check& check)
{
   const Rig rig = makeArmRig();
   Animation swing = makeSwing();
   const Vec2 target = tipOn(rig, swing, 2, forearm) + Vec2{-12, 8};
   movePathPoint(rig, swing, 2, forearm, target);
   check(distance(tipOn(rig, swing, 2, forearm), target) < reachTolerance, "dragging a key dot puts the tip there");
   check(keyedPathFrames(rig, swing, forearm) == std::set<int>{0, 2, 10}, "dragging a key dot adds no other key");
}

void testMovingInBetween(const Check& check)
{
   const Rig rig = makeArmRig();
   Animation swing = makeSwing();
   const Vec2 tip = tipOn(rig, swing, 6, forearm);
   const Vec2 shoulder = solveWorld(rig, samplePose(rig, swing, 6)).origin(upperArm);
   const Vec2 target = tip + (shoulder - tip) * 0.2;  // bends the elbow
   const Vec2 firstTip = tipOn(rig, swing, 0, forearm);
   movePathPoint(rig, swing, 6, forearm, target);
   check(keyedPathFrames(rig, swing, forearm).contains(6), "dragging an in-between dot keys that frame");
   check(distance(tipOn(rig, swing, 6, forearm), target) < reachTolerance, "the new key puts the tip on the dragged point");
   check(distance(tipOn(rig, swing, 0, forearm), firstTip) < 1e-6, "the other keys keep their poses");
}

void testMovingThroughIk(const Check& check)
{
   const Rig rig = makeIkLegRig();
   Animation step;
   step.name = "step";
   step.frameCount = 8;
   const Vec2 target = tipOn(rig, step, 4, shin) + Vec2{15, 10};
   movePathPoint(rig, step, 4, shin, target);
   check(distance(tipOn(rig, step, 4, shin), target) < reachTolerance, "dragging a foot's dot moves its IK target so the foot lands there");
   check(step.bones.contains(3) && !step.bones.contains(shin), "an IK chain is keyed through its target");
}

void testEvenOutSpacing(const Check& check)
{
   const Rig rig = makeArmRig();
   Animation swing = makeSwing();
   const Vec2 start = tipOn(rig, swing, 0, forearm);
   const Vec2 end = tipOn(rig, swing, 10, forearm);
   evenOutPathSpacing(rig, swing, forearm, 0, 10);
   std::vector<double> steps;
   for (int f = 1; f <= 10; ++f)
   {
      steps.push_back(distance(tipOn(rig, swing, f - 1, forearm), tipOn(rig, swing, f, forearm)));
   }
   const auto [shortest, longest] = std::minmax_element(steps.begin(), steps.end());
   check((*longest - *shortest) < (0.05 * *longest), "evening out the spacing makes every frame travel as far");
   check(
      (distance(tipOn(rig, swing, 0, forearm), start) < 1e-6) && (distance(tipOn(rig, swing, 10, forearm), end) < 1e-6),
      "evening out the spacing keeps both ends of the range"
   );
}
}  // namespace

void testMotionPath(const Check& check)
{
   testTrailFollowsPoses(check);
   testMovingKeyedPoint(check);
   testMovingInBetween(check);
   testMovingThroughIk(check);
   testEvenOutSpacing(check);
}
