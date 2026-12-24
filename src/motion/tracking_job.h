#pragma once

#include <atomic>
#include <expected>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "motion/motion_tracking.h"

// Tracks a video on a thread of its own, so the editor stays responsive; it can be cancelled.
class TrackingJob
{
public:
   TrackingJob() = default;
   ~TrackingJob();
   TrackingJob(const TrackingJob&) = delete;
   TrackingJob& operator=(const TrackingJob&) = delete;

   void start(const std::filesystem::path& video, FingerTracking fingers);
   void cancel();

   bool isRunning() const;

   // The share of the video tracked so far (0..1).
   float progress() const;

   // The result once the job has finished; empty while it runs and after it was taken.
   std::optional<std::expected<TrackedClip, std::string>> takeResult();

private:
   TrackingProgress _progress;
   mutable std::mutex _mutex;
   std::optional<std::expected<TrackedClip, std::string>> _result;
   bool _isRunning = false;
   std::atomic<bool> _isCancelled = false;
   std::thread _thread;
};
