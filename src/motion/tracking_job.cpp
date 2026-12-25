#include "motion/tracking_job.h"

void TrackingJob::start(const std::filesystem::path& video, FingerTracking fingers)
{
   startWork([video, fingers](JobProgress& progress) { return trackVideo(video, fingers, progress); });
}
