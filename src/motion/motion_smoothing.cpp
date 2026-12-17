#include "motion/motion_smoothing.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

#include "motion/body_measures.h"

namespace
{
// Tuned on generated walks with tracker-like jitter (a few % of the torso length) at 30 fps:
// a joint at rest loses more than half its jitter, a swinging leg keeps its peaks.
constexpr OneEuroFilter::Settings jointSmoothing{.minimumCutoffHz = 1.5, .speedFactor = 4.0, .speedCutoffHz = 1.0};

double smoothingFactor(double cutoffHz, double samplesPerSecond)
{
   const double timeConstant = 1.0 / (2.0 * std::numbers::pi * cutoffHz);
   return 1.0 / (1.0 + timeConstant * samplesPerSecond);
}

std::optional<size_t> previousSeen(const BodyTrack& track, int joint, size_t frame)
{
   for (size_t i = frame; i-- > 0;)
   {
      if (isSeen(track.frames[i].joints[joint]))
      {
         return i;
      }
   }
   return std::nullopt;
}

std::optional<size_t> nextSeen(const BodyTrack& track, int joint, size_t frame)
{
   for (size_t i = frame + 1; i < track.frames.size(); ++i)
   {
      if (isSeen(track.frames[i].joints[joint]))
      {
         return i;
      }
   }
   return std::nullopt;
}

// A joint that was not seen takes its place from the nearest frames that saw it, blended
// between them. Its confidence stays low, so measurements still leave it out.
void fillUnseen(BodyTrack& track, int joint)
{
   for (size_t frame = 0; frame < track.frames.size(); ++frame)
   {
      JointSample& sample = track.frames[frame].joints[joint];
      if (isSeen(sample))
      {
         continue;
      }
      const auto before = previousSeen(track, joint, frame);
      const auto after = nextSeen(track, joint, frame);
      if (before && after)
      {
         const Vec2 a = track.frames[*before].joints[joint].position;
         const Vec2 b = track.frames[*after].joints[joint].position;
         const double t = static_cast<double>(frame - *before) / static_cast<double>(*after - *before);
         sample.position = a + (b - a) * t;
      }
      else if (before || after)
      {
         sample.position = track.frames[before ? *before : *after].joints[joint].position;
      }
   }
}
}  // namespace

OneEuroFilter::OneEuroFilter(Settings settings, double samplesPerSecond) : _settings(settings), _samplesPerSecond(samplesPerSecond)
{
}

double OneEuroFilter::filter(double value)
{
   if (!_hasPrevious)
   {
      _hasPrevious = true;
      _previous = value;
      return value;
   }
   const double speed = (value - _previous) * _samplesPerSecond;
   const double speedFactor = smoothingFactor(_settings.speedCutoffHz, _samplesPerSecond);
   _previousSpeed += (speed - _previousSpeed) * speedFactor;
   const double cutoff = _settings.minimumCutoffHz + _settings.speedFactor * std::abs(_previousSpeed);
   _previous += (value - _previous) * smoothingFactor(cutoff, _samplesPerSecond);
   return _previous;
}

std::vector<double> smoothWithoutLag(const std::vector<double>& values, OneEuroFilter::Settings settings, double samplesPerSecond)
{
   std::vector<double> forwards(values.size());
   OneEuroFilter ahead(settings, samplesPerSecond);
   for (size_t i = 0; i < values.size(); ++i)
   {
      forwards[i] = ahead.filter(values[i]);
   }
   OneEuroFilter back(settings, samplesPerSecond);
   std::vector<double> result(values.size());
   for (size_t i = values.size(); i-- > 0;)
   {
      result[i] = (forwards[i] + back.filter(values[i])) * 0.5;
   }
   return result;
}

void steadyTrack(BodyTrack& track)
{
   if (track.frames.empty())
   {
      return;
   }
   // The filter works in torso lengths, so a person far away is smoothed like one close up.
   const double unit = std::max(measureBody(track).torso, 1.0);
   for (int joint = 0; joint < jointCount; ++joint)
   {
      fillUnseen(track, joint);
      std::vector<double> xs;
      std::vector<double> ys;
      for (const BodyFrame& frame : track.frames)
      {
         xs.push_back(frame.joints[joint].position.x / unit);
         ys.push_back(frame.joints[joint].position.y / unit);
      }
      xs = smoothWithoutLag(xs, jointSmoothing, track.framesPerSecond);
      ys = smoothWithoutLag(ys, jointSmoothing, track.framesPerSecond);
      for (size_t i = 0; i < track.frames.size(); ++i)
      {
         track.frames[i].joints[joint].position = {xs[i] * unit, ys[i] * unit};
      }
   }
}
