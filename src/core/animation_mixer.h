#pragma once

#include <string>
#include <vector>

#include "core/animation.h"
#include "core/physics.h"
#include "core/pose.h"
#include "core/rig.h"

// Plays animations together the way a game runtime does (Spine's AnimationState): on each track
// animations follow one another with a crossfade, and higher tracks override the lower ones for
// the bones they key. Nothing here changes the animations.

// One animation on a track. It crossfades in from the step before over `mixSeconds`.
struct MixStep
{
   friend bool operator==(const MixStep&, const MixStep&) = default;

   int animation = 0;  // index into the animation list
   double mixSeconds = 0.2;
};

// A track plays its steps one after another, each once through, and loops the last one.
// `alpha` scales how strongly the track overrides the tracks below it (1: fully).
struct MixTrack
{
   friend bool operator==(const MixTrack&, const MixTrack&) = default;

   std::vector<MixStep> steps;
   double alpha = 1.0;
};

// A saved preview: what plays on which track, and how fast. Saved in the project file.
struct MixSetup
{
   friend bool operator==(const MixSetup&, const MixSetup&) = default;

   std::string name;  // empty: named after its animations
   std::vector<MixTrack> tracks;
   double speed = 1.0;
};

// Seconds one playthrough of `animation` lasts (ping-pong counts both directions).
double playthroughSeconds(const Animation& animation);

// Seconds until the last step of `track` has played once.
double trackSeconds(const std::vector<Animation>& animations, const MixTrack& track);

// Plays a mix over time the way a game runtime does: the tracks are mixed first, then the physics
// constraints sway on the mixed movement, so the sway carries through crossfades and from the end
// of the mix into its start. The same times asked in the same order give the same poses.
class MixPlayer
{
public:
   MixPlayer(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks);

   // The pose `seconds` after the tracks started. Time runs on from the last pose asked for: an
   // earlier `seconds` means the mix started over after its end, and the sway carries on.
   Pose poseAt(double seconds);

private:
   // Moves the sway on to `seconds` into the current round, in updates of 1/60 s.
   void advanceTo(double seconds);

   const Rig& _rig;
   const std::vector<Animation>& _animations;
   std::vector<MixTrack> _tracks;
   SwaySimulation _sway;
   long long _updates = 0;    // sway updates since the first round started
   double _roundStart = 0;    // when the current round started, in seconds since the first
   double _roundSeconds = 0;  // the last time asked for, into the current round
};

// The pose of all tracks `seconds` after they started, the sway from rest at the start. Track 0
// plays over the setup pose.
Pose mixTracks(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks, double seconds);

// Seconds until the longest track has played once: then the mix starts over.
double mixSeconds(const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks);

// The name to show for `mix`: its own, or its animations ("idle > run + punch": `>` plays one
// after another, `+` on top).
std::string mixLabel(const MixSetup& mix, const std::vector<Animation>& animations);

// Takes a deleted animation out of the mixes: its steps go, later animations move up one index.
void forgetAnimation(std::vector<MixSetup>& mixes, int deletedAnimation);
