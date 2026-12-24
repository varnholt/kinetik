#include "motion/pose_detector.h"

// Builds without pose tracking (KINETIK_POSE_TRACKING off) still offer the dialog; it says why
// it cannot track.
std::optional<std::string> missingPoseTracking()
{
   return "This build of Kinetik has no pose tracking. Download Kinetik from its releases page, or build it with the CMake "
          "option KINETIK_POSE_TRACKING=ON.";
}

std::optional<std::string> missingFingerTracking()
{
   return missingPoseTracking();
}

std::expected<std::unique_ptr<PoseDetector>, std::string> createPoseDetector(FingerTracking)
{
   return std::unexpected(*missingPoseTracking());
}
