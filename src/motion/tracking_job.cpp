#include "motion/tracking_job.h"

#include <algorithm>

TrackingJob::~TrackingJob()
{
   cancel();
}

void TrackingJob::start(const std::filesystem::path& video, FingerTracking fingers)
{
   cancel();
   _progress.framesDone = 0;
   _progress.framesExpected = 0;
   {
      std::scoped_lock lock(_mutex);
      _result.reset();
      _isRunning = true;
   }
   _isCancelled = false;
   _thread = std::thread(
      [this, video, fingers]
      {
         auto result = trackVideo(video, fingers, _progress, _isCancelled);
         std::scoped_lock lock(_mutex);
         _result = std::move(result);
         _isRunning = false;
      }
   );
}

void TrackingJob::cancel()
{
   if (_thread.joinable())
   {
      _isCancelled = true;
      _thread.join();
   }
   std::scoped_lock lock(_mutex);
   _isRunning = false;
}

bool TrackingJob::isRunning() const
{
   std::scoped_lock lock(_mutex);
   return _isRunning;
}

float TrackingJob::progress() const
{
   const int expected = _progress.framesExpected;
   return (expected <= 0) ? 0.0f : std::min(1.0f, static_cast<float>(_progress.framesDone) / static_cast<float>(expected));
}

std::optional<std::expected<TrackedClip, std::string>> TrackingJob::takeResult()
{
   std::scoped_lock lock(_mutex);
   auto result = std::move(_result);
   _result.reset();
   return result;
}
