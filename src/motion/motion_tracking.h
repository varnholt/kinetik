#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "core/background_job.h"
#include "core/image.h"
#include "motion/body_track.h"
#include "motion/pose_detector.h"

// Reads a video and tracks the person in it, frame by frame. Slow (a few seconds for a short
// clip), so it is meant to run on its own thread.

// Frames are tracked at this size (longer side, in pixels): big enough for the detector to see
// hands and feet of a person who fills a third of the picture.
constexpr int trackedLongestSide = 640;

// Clips are actions, not films: longer videos are tracked up to this length.
constexpr double longestTrackedSeconds = 20.0;

struct TrackedClip
{
   BodyTrack track;            // steadied, ready to drive a rig
   std::vector<Image> frames;  // small pictures of the video, to show the track over
};

// Counts the frames tracked in `progress`; stops early, with an error, once it is cancelled.
std::expected<TrackedClip, std::string> trackVideo(const std::filesystem::path& path, FingerTracking fingers, JobProgress& progress);
