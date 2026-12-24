#pragma once

#include <expected>
#include <memory>
#include <optional>
#include <string>

#include "core/image.h"
#include "motion/body_track.h"

// Finds the joints of one person in video frames. Frames come in order: the detector follows the
// person from one frame to the next and looks over the whole picture again when it loses them.
class PoseDetector
{
public:
   virtual ~PoseDetector() = default;

   virtual BodyFrame detect(const Image& frame) = 0;
};

// Fingers need a second model, run on each hand: tracking takes about three times as long.
enum class FingerTracking
{
   Off,
   On
};

// The detector this build of Kinetik has, or what is missing for one. Without the hand model it
// tracks the body only.
std::expected<std::unique_ptr<PoseDetector>, std::string> createPoseDetector(FingerTracking fingers = FingerTracking::Off);

// What keeps this build from tracking poses (no pose model, built without it), or nothing.
std::optional<std::string> missingPoseTracking();

// What keeps this build from tracking fingers (no hand model, no pose tracking), or nothing.
std::optional<std::string> missingFingerTracking();
