#include "motion/camera.h"

// Systems Kinetik cannot read cameras on yet (macOS). Builds without pose tracking use it too;
// they say what is missing (missingPoseTracking) before a camera is ever opened.

std::vector<std::string> listCameras()
{
   return {};
}

std::expected<std::unique_ptr<VideoReader>, std::string> openCamera(int, int)
{
   return std::unexpected("The live camera works on Windows and Linux so far, not yet on this system.");
}
