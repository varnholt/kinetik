#pragma once

#include <string>
#include <vector>

#include "core/animation.h"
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

// The pose of all tracks `seconds` after they started. Track 0 plays over the setup pose.
Pose mixTracks(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks, double seconds);

// Seconds until the longest track has played once: then the mix starts over.
double mixSeconds(const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks);

// The name to show for `mix`: its own, or its animations ("idle > run + punch": `>` plays one
// after another, `+` on top).
std::string mixLabel(const MixSetup& mix, const std::vector<Animation>& animations);

// Takes a deleted animation out of the mixes: its steps go, later animations move up one index.
void forgetAnimation(std::vector<MixSetup>& mixes, int deletedAnimation);
