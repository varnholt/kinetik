#pragma once

#include <optional>
#include <vector>

#include "motion/body_track.h"

// Steadies a tracked body before it drives a rig: trackers jitter by a few pixels from frame
// to frame and lose a hand or a foot now and then.

// The One Euro filter (Casiez et al., 2012): strong smoothing while a value rests, little lag
// while it moves fast.
class OneEuroFilter
{
public:
   struct Settings
   {
      double minimumCutoffHz = 1.0;  // smoothing at rest: lower is steadier
      double speedFactor = 0.5;      // how quickly the smoothing gives way when the value moves
      double speedCutoffHz = 1.0;    // smoothing of the speed estimate itself
   };

   OneEuroFilter(Settings settings, double samplesPerSecond);

   double filter(double value);
   // The same for samples that come at their own pace (a live camera): `seconds` since the last one.
   double filterAfter(double value, double seconds);

private:
   double filterAt(double value, double samplesPerSecond);

   Settings _settings;
   double _samplesPerSecond;
   bool _hasPrevious = false;
   double _previous = 0;
   double _previousSpeed = 0;
};

// Runs the filter over all values forwards and backwards and averages both, so the result does
// not trail behind the motion.
std::vector<double> smoothWithoutLag(const std::vector<double>& values, OneEuroFilter::Settings settings, double samplesPerSecond);

// Fills the frames where a joint was not seen from the frames around them, then smooths every
// joint. The amount of smoothing follows the size of the person in the video.
void steadyTrack(BodyTrack& track);

// Steadies a body that comes in live, frame by frame, as a camera delivers it: each joint is
// smoothed with what came before (there is no after yet), and a joint the tracker loses keeps
// the place it was last seen at.
class LiveBodySteadier
{
public:
   BodyFrame steady(const BodyFrame& body, double seconds);

private:
   struct JointFilters
   {
      OneEuroFilter x;
      OneEuroFilter y;
      double lastSeconds = 0;
      Vec2 lastPosition;
   };

   std::vector<std::optional<JointFilters>> _joints = std::vector<std::optional<JointFilters>>(jointCount);
   double _unit = 0;  // the person's torso length, in pixels
};
