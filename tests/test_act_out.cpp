// Acting out: a dragged movement recorded over the playing animation becomes keys.

#include <cmath>
#include <numbers>

#include "check.h"
#include "core/pose.h"
#include "motion/key_reduction.h"
#include "motion/performance_take.h"

namespace
{
constexpr int frameCount = 24;
constexpr int arm = 1;
constexpr int leg = 2;
constexpr double swingDegrees = 40.0;

Rig makeArmAndLegRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"arm", 0, {0, 60}, -90, {1, 1}, 40, ""});
   rig.bones.push_back({"leg", 0, {0, 20}, -90, {1, 1}, 50, ""});
   return rig;
}

// An animation in which the arm already moves sideways and the leg already turns.
Animation makeKeyedAnimation()
{
   Animation animation;
   animation.frameCount = frameCount;
   animation.bones[arm].translate = {{0, {0, 0}, {}}, {12, {8, 0}, {}}, {frameCount, {0, 0}, {}}};
   animation.bones[leg].rotate = {{0, -20.0, {}}, {12, 20.0, {}}, {frameCount, -20.0, {}}};
   return animation;
}

// The arm's swing the artist drags: degrees away from its setup on `frame`.
double swingAt(int frame)
{
   return swingDegrees * std::sin(2.0 * std::numbers::pi * frame / frameCount);
}

// A drag that turns the arm on frames first..last over the keyed animation, plus `jitter`
// degrees of shaking hand on every other frame.
PerformanceTake dragArm(const Rig& rig, const Animation& animation, int first, int last, double jitter = 0)
{
   PerformanceTake take;
   for (int frame = first; frame <= last; ++frame)
   {
      Pose pose = samplePose(rig, animation, frame);
      pose.bones[arm].rotation = rig.bones[arm].rotation + swingAt(frame) + (((frame % 2) == 0) ? jitter : -jitter);
      take.capture(frame, pose, {arm});
   }
   return take;
}

void testOnlyDraggedChannelsGetKeys(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   const Animation before = makeKeyedAnimation();
   Animation animation = before;
   const int written = writeTake(rig, animation, dragArm(rig, before, 0, frameCount - 1), {.detail = 0.5, .smoothing = 0});
   check(written > 2, "a dragged swing becomes keys");
   check(!animation.bones[arm].rotate.empty(), "the turned arm gets rotate keys");
   check(animation.bones[arm].translate.size() == before.bones.at(arm).translate.size(), "the arm's move keys stay as they were");
   check(animation.bones[leg].rotate.size() == before.bones.at(leg).rotate.size(), "a bone nobody dragged keeps its keys");
   check(animation.bones[leg].translate.empty(), "and gets no new ones");
   check(findKey(animation.bones[arm].rotate, frameCount) != nullptr, "a take over the whole loop closes the loop");
}

void testKeysStayWithinTolerance(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   const Animation before = makeKeyedAnimation();
   for (const double detail : {0.2, 0.5, 0.9})
   {
      Animation animation = before;
      writeTake(rig, animation, dragArm(rig, before, 0, frameCount - 1), {.detail = detail, .smoothing = 0});
      double worst = 0;
      for (int frame = 0; frame < frameCount; ++frame)
      {
         worst = std::max(worst, std::abs(*sampleKeys(animation.bones[arm].rotate, frame) - swingAt(frame)));
      }
      check(worst <= toleranceDegrees(detail) + 1e-9, "the keys follow the drag within the tolerance of the detail");
   }
}

void testRecordingReplacesOnlyItsRange(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   Animation before = makeKeyedAnimation();
   before.bones[arm].rotate = {{0, 0.0, {}}, {6, 30.0, {}}, {12, 10.0, {}}, {18, -30.0, {}}, {frameCount, 0.0, {}}};
   Animation animation = before;
   constexpr int first = 8;
   constexpr int last = 15;
   writeTake(rig, animation, dragArm(rig, before, first, last), {.detail = 0.5, .smoothing = 0});
   Keys<double>& keys = animation.bones[arm].rotate;
   const Key<double>* middle = findKey(keys, 12);
   check((middle == nullptr) || (middle->value != 10.0), "keys inside the recorded frames are replaced");
   check((findKey(keys, 6) != nullptr) && (findKey(keys, 18) != nullptr), "keys outside stay");
   bool outsideUnchanged = true;
   for (int frame = 0; frame <= frameCount; ++frame)
   {
      if ((frame >= first) && (frame <= last))
      {
         continue;
      }
      outsideUnchanged = outsideUnchanged && (std::abs(*sampleKeys(keys, frame) - *sampleKeys(before.bones.at(arm).rotate, frame)) < 1e-9);
   }
   check(outsideUnchanged, "the motion before and after the recorded frames plays as before");
   check(std::abs(*sampleKeys(keys, first) - swingAt(first)) < 1e-9, "the recording starts with the dragged pose");
}

void testDetailChangesKeyCount(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   const Animation before = makeKeyedAnimation();
   const PerformanceTake take = dragArm(rig, before, 0, frameCount - 1);
   Animation coarse = before;
   Animation fine = before;
   const int few = writeTake(rig, coarse, take, {.detail = 0.0, .smoothing = 0});
   const int many = writeTake(rig, fine, take, {.detail = 1.0, .smoothing = 0});
   check(few < many, "less detail gives fewer keys");
}

void testSmoothingTakesOutJitter(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   const Animation before = makeKeyedAnimation();
   constexpr double jitter = 2.0;
   const PerformanceTake shaky = dragArm(rig, before, 0, frameCount - 1, jitter);
   Animation raw = before;
   Animation smooth = before;
   const int rawKeys = writeTake(rig, raw, shaky, {.detail = 0.7, .smoothing = 0});
   const int smoothKeys = writeTake(rig, smooth, shaky, {.detail = 0.7, .smoothing = 1});
   check(smoothKeys < rawKeys, "smoothing takes out the shake of the hand, so fewer keys are needed");
   double worst = 0;
   for (int frame = 0; frame < frameCount; ++frame)
   {
      worst = std::max(worst, std::abs(*sampleKeys(smooth.bones[arm].rotate, frame) - swingAt(frame)));
   }
   check(worst < swingDegrees * 0.25, "the smoothed swing keeps its shape");
}

void testUntouchedTakeWritesNothing(const Check& check)
{
   const Rig rig = makeArmAndLegRig();
   const Animation before = makeKeyedAnimation();
   PerformanceTake take;
   for (int frame = 0; frame < frameCount; ++frame)
   {
      take.capture(frame, samplePose(rig, before, frame), {leg});
   }
   Animation animation = before;
   check(writeTake(rig, animation, take, {}) == 0, "holding a bone where its keys already have it writes no keys");
}
}  // namespace

void testActOut(const Check& check)
{
   testOnlyDraggedChannelsGetKeys(check);
   testKeysStayWithinTolerance(check);
   testRecordingReplacesOnlyItsRange(check);
   testDetailChangesKeyCount(check);
   testSmoothingTakesOutJitter(check);
   testUntouchedTakeWritesNothing(check);
}
