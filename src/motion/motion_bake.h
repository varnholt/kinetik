#pragma once

#include <string>

#include "core/animation.h"
#include "core/rig.h"
#include "motion/body_track.h"
#include "motion/motion_retarget.h"

// Turns a retargeted clip into an animation with clean keys.

struct BakeSettings
{
   std::string name = "motion";
   double framesPerSecond = 12;
   // 0: only the big moves (few keys), 1: every nuance the video holds (many keys).
   double detail = 0.5;
   bool isLoop = false;  // the last frame returns to the first, and the animation loops
};

// Samples the clip between the plan's start and end on the animation's frame grid and keys the
// bones the plan drives, keeping only the keys `detail` asks for.
Animation bakeMotion(const Rig& rig, const RetargetPlan& plan, const BodyTrack& track, const BakeSettings& settings);

// Where a clip starting at `startSeconds` best returns to its first pose, searched up to
// `endSeconds`: the length of one cycle of a walk, run or idle.
struct LoopMatch
{
   double endSeconds = 0;
   double mismatch = 0;  // how far the poses differ, in torso lengths: below 0.1 loops cleanly
};

LoopMatch findLoop(const BodyTrack& track, double startSeconds, double endSeconds);

// A loop match close enough to play without a visible jump.
bool isCleanLoop(const LoopMatch& match);

// Puts `motion` into `target` from `atFrame` on: its keys replace the target's keys in that
// range on the channels it drives, and the target grows if it is too short.
void placeMotion(Animation& target, const Animation& motion, int atFrame);

int keyCount(const Animation& animation);
