#pragma once

#include <expected>
#include <filesystem>
#include <string>

#include "core/background_job.h"
#include "motion/motion_tracking.h"

// Tracks a video on a thread of its own, so the editor stays responsive; it can be cancelled.
class TrackingJob : public BackgroundJob<std::expected<TrackedClip, std::string>>
{
public:
   void start(const std::filesystem::path& video, FingerTracking fingers);
};
