#include "motion/live_tracking.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "motion/motion_smoothing.h"

namespace
{
// How quickly the shown tracking rate follows changes: the share of each new measurement.
constexpr double rateLearning = 0.1;
// Two pictures tracked closer than this count as this far apart.
constexpr double shortestInterval = 1e-3;
}  // namespace

LiveTracking::~LiveTracking()
{
   stop();
}

void LiveTracking::start(SourceOpener openSource, DetectorMaker makeDetector)
{
   stop();
   {
      std::scoped_lock lock(_mutex);
      _waitingPicture.reset();
      _isSourceDone = false;
      _latest.reset();
      _error.clear();
      _isRunning = true;
   }
   _trackedPerSecond = 0;
   _isStopping = false;
   _startTime = std::chrono::steady_clock::now();
   _thread = std::thread([this, open = std::move(openSource), make = std::move(makeDetector)] { run(open, make); });
}

void LiveTracking::stop()
{
   if (!_thread.joinable())
   {
      return;
   }
   {
      std::scoped_lock lock(_mutex);
      _isStopping = true;
   }
   _pictureArrived.notify_all();
   _thread.join();
}

bool LiveTracking::isRunning() const
{
   std::scoped_lock lock(_mutex);
   return _isRunning;
}

std::string LiveTracking::error() const
{
   std::scoped_lock lock(_mutex);
   return _error;
}

void LiveTracking::setMirrored(bool isMirrored)
{
   _isMirrored = isMirrored;
}

std::optional<LiveFrame> LiveTracking::takeLatest()
{
   std::scoped_lock lock(_mutex);
   return std::exchange(_latest, std::nullopt);
}

double LiveTracking::trackedPerSecond() const
{
   return _trackedPerSecond;
}

double LiveTracking::secondsSinceStart() const
{
   return std::chrono::duration<double>(std::chrono::steady_clock::now() - _startTime).count();
}

void LiveTracking::run(const SourceOpener& openSource, const DetectorMaker& makeDetector)
{
   const std::string problem = trackSource(openSource, makeDetector);
   std::scoped_lock lock(_mutex);
   _error = problem;
   _isRunning = false;
}

std::string LiveTracking::trackSource(const SourceOpener& openSource, const DetectorMaker& makeDetector)
{
   auto source = openSource();
   if (!source)
   {
      return source.error();
   }
   auto detector = makeDetector();
   if (!detector)
   {
      return detector.error();
   }
   std::thread capturing([&] { capture(**source); });
   std::string problem;
   try
   {
      track(**detector);
   }
   catch (const std::exception& error)
   {
      problem = std::string("Tracking stopped: ") + error.what();
   }
   {
      std::scoped_lock lock(_mutex);
      _isStopping = true;  // the source may still be delivering when tracking ends
   }
   capturing.join();
   return problem;
}

void LiveTracking::capture(VideoReader& source)
{
   while (!_isStopping)
   {
      std::optional<Image> picture = source.nextFrame();
      const double seconds = secondsSinceStart();
      {
         std::scoped_lock lock(_mutex);
         if (!picture)
         {
            _isSourceDone = true;
         }
         else
         {
            _waitingPicture = std::move(picture);
            _waitingSeconds = seconds;
         }
      }
      _pictureArrived.notify_all();
      if (!picture)
      {
         return;
      }
   }
}

void LiveTracking::track(PoseDetector& detector)
{
   LiveBodySteadier steadier;
   bool wasMirrored = _isMirrored;
   double lastTracked = 0;
   for (;;)
   {
      Image picture;
      double seconds = 0;
      {
         std::unique_lock lock(_mutex);
         _pictureArrived.wait(lock, [&] { return _isStopping || _waitingPicture || _isSourceDone; });
         if (_isStopping || !_waitingPicture)
         {
            return;
         }
         picture = std::move(*_waitingPicture);
         _waitingPicture.reset();
         seconds = _waitingSeconds;
      }
      const bool isMirrored = _isMirrored;
      if (isMirrored != wasMirrored)
      {
         steadier = {};  // the joints swap sides: nothing to smooth between before and after
         wasMirrored = isMirrored;
      }
      if (isMirrored)
      {
         picture = mirrored(picture);
      }
      const BodyFrame body = steadier.steady(detector.detect(picture), seconds);
      const double now = secondsSinceStart();
      if (lastTracked > 0)
      {
         const double rate = 1.0 / std::max(now - lastTracked, shortestInterval);
         _trackedPerSecond = (_trackedPerSecond <= 0) ? rate : (_trackedPerSecond + (rate - _trackedPerSecond) * rateLearning);
      }
      lastTracked = now;
      std::scoped_lock lock(_mutex);
      _latest = LiveFrame{std::move(picture), body, seconds};
   }
}

Image mirrored(const Image& image)
{
   Image result(image.width, image.height);
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         result.at(image.width - 1 - x, y) = image.at(x, y);
      }
   }
   return result;
}
