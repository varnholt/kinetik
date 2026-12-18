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
// Two samples closer than this count as this far apart, so a doubled frame cannot divide by zero.
constexpr double shortestSampleSeconds = 1e-3;
// A live body is smoothed in torso lengths too; the torso is learned slowly, as it is measured.
constexpr double torsoLearning = 0.1;
// The torso is about this many shoulder widths long, for a person whose hips are out of the picture.
constexpr double torsoPerShoulderWidth = 1.4;
// A joint lost for longer than this starts afresh when it is found again, instead of gliding there.
constexpr double forgetSeconds = 0.5;
constexpr double unusedRate = 1.0;

double smoothingFactor(double cutoffHz, double samplesPerSecond)
{
   const double timeConstant = 1.0 / (2.0 * std::numbers::pi * cutoffHz);
   return 1.0 / (1.0 + timeConstant * samplesPerSecond);
}

// The torso length on one frame, from the shoulders when the hips are not seen; 0 when unknown.
double torsoOf(const BodyFrame& body)
{
   if (isJointSeen(body, Joint::Neck) && isJointSeen(body, Joint::HipCentre))
   {
      return lengthOf(jointPosition(body, Joint::Neck) - jointPosition(body, Joint::HipCentre));
   }
   if (isSeen(body[Joint::LeftShoulder]) && isSeen(body[Joint::RightShoulder]))
   {
      return lengthOf(body[Joint::LeftShoulder].position - body[Joint::RightShoulder].position) * torsoPerShoulderWidth;
   }
   return 0;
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
   return filterAt(value, _samplesPerSecond);
}

double OneEuroFilter::filterAfter(double value, double seconds)
{
   return filterAt(value, 1.0 / std::max(seconds, shortestSampleSeconds));
}

double OneEuroFilter::filterAt(double value, double samplesPerSecond)
{
   if (!_hasPrevious)
   {
      _hasPrevious = true;
      _previous = value;
      return value;
   }
   const double speed = (value - _previous) * samplesPerSecond;
   const double speedFactor = smoothingFactor(_settings.speedCutoffHz, samplesPerSecond);
   _previousSpeed += (speed - _previousSpeed) * speedFactor;
   const double cutoff = _settings.minimumCutoffHz + _settings.speedFactor * std::abs(_previousSpeed);
   _previous += (value - _previous) * smoothingFactor(cutoff, samplesPerSecond);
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

BodyFrame LiveBodySteadier::steady(const BodyFrame& body, double seconds)
{
   const double torso = torsoOf(body);
   if (torso > 0)
   {
      _unit = (_unit <= 0) ? torso : (_unit + (torso - _unit) * torsoLearning);
   }
   if (_unit <= 0)
   {
      return body;
   }
   BodyFrame steadied = body;
   for (int joint = 0; joint < jointCount; ++joint)
   {
      JointSample& sample = steadied.joints[joint];
      std::optional<JointFilters>& filters = _joints[static_cast<size_t>(joint)];
      if (!isSeen(sample))
      {
         if (filters)
         {
            sample.position = filters->lastPosition;
         }
         continue;
      }
      if (filters && ((seconds - filters->lastSeconds) > forgetSeconds))
      {
         filters.reset();
      }
      // each sample brings its own pace (filterAfter), so the filters' fixed rate is never used
      if (!filters)
      {
         filters = JointFilters{{jointSmoothing, unusedRate}, {jointSmoothing, unusedRate}, seconds, {}};
      }
      const double elapsed = seconds - filters->lastSeconds;
      sample.position = {
         filters->x.filterAfter(sample.position.x / _unit, elapsed) * _unit,
         filters->y.filterAfter(sample.position.y / _unit, elapsed) * _unit,
      };
      filters->lastSeconds = seconds;
      filters->lastPosition = sample.position;
   }
   return steadied;
}
