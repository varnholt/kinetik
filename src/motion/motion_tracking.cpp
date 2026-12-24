#include "motion/motion_tracking.h"

#include <cmath>
#include <exception>

#include "motion/camera_pan.h"
#include "motion/motion_smoothing.h"
#include "motion/pose_detector.h"
#include "motion/video_reader.h"

namespace
{
constexpr int shownLongestSide = 320;

Image shownFrame(const Image& frame)
{
   int width = frame.width;
   int height = frame.height;
   fitFrameSize(width, height, shownLongestSide);
   return shrunkTo(frame, width, height);
}

// Joints in the small shown pictures' pixels, so the track lines up with them.
void scaleTrack(BodyTrack& track, double factor)
{
   for (BodyFrame& body : track.frames)
   {
      for (JointSample& joint : body.joints)
      {
         joint.position = joint.position * factor;
      }
   }
}
}  // namespace

std::expected<TrackedClip, std::string>
trackVideo(const std::filesystem::path& path, FingerTracking fingers, TrackingProgress& progress, const std::atomic<bool>& isCancelled)
{
   auto detector = createPoseDetector(fingers);
   if (!detector)
   {
      return std::unexpected(detector.error());
   }
   auto reader = openVideo(path, trackedLongestSide);
   if (!reader)
   {
      return std::unexpected(reader.error());
   }
   const VideoInfo& info = (*reader)->info();
   const int frameLimit = static_cast<int>(std::ceil(longestTrackedSeconds * info.framesPerSecond));
   progress.framesExpected = std::min(frameLimit, static_cast<int>(std::lround(info.durationSeconds * info.framesPerSecond)));

   TrackedClip clip;
   clip.track.framesPerSecond = info.framesPerSecond;
   try
   {
      while (!isCancelled && (static_cast<int>(clip.track.frames.size()) < frameLimit))
      {
         const auto frame = (*reader)->nextFrame();
         if (!frame)
         {
            break;
         }
         clip.track.frames.push_back((*detector)->detect(*frame));
         clip.frames.push_back(shownFrame(*frame));
         progress.framesDone = static_cast<int>(clip.track.frames.size());
      }
   }
   catch (const std::exception& error)
   {
      return std::unexpected(std::string("Tracking stopped: ") + error.what());
   }
   if (isCancelled)
   {
      return std::unexpected("Cancelled");
   }
   if (clip.track.frames.empty())
   {
      return std::unexpected("The video holds no frames Kinetik could read.");
   }
   const Image& shown = clip.frames.front();
   clip.track.videoWidth = shown.width;
   clip.track.videoHeight = shown.height;
   scaleTrack(clip.track, static_cast<double>(shown.width) / info.width);
   clip.track.backgroundShift = measureBackgroundShift(clip.frames, clip.track);
   steadyTrack(clip.track);
   return clip;
}
