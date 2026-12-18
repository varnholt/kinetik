#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/image.h"
#include "motion/body_track.h"
#include "motion/pose_detector.h"
#include "motion/video_reader.h"

// Tracks the person in front of a camera live, on threads of their own: one takes the camera's
// pictures as they come, the other finds the joints on the newest one. A picture that comes while
// the last one is still being tracked replaces it, so the result never lags behind.

// One tracked picture.
struct LiveFrame
{
   Image picture;       // as tracked (mirrored if asked for), for showing the joints over it
   BodyFrame body;      // steadied, in the picture's pixels
   double seconds = 0;  // when the camera took it, counted from the start
};

class LiveTracking
{
public:
   using SourceOpener = std::function<std::expected<std::unique_ptr<VideoReader>, std::string>()>;
   using DetectorMaker = std::function<std::expected<std::unique_ptr<PoseDetector>, std::string>()>;

   LiveTracking() = default;
   ~LiveTracking();
   LiveTracking(const LiveTracking&) = delete;
   LiveTracking& operator=(const LiveTracking&) = delete;

   // Opens the source (a camera) and the detector on the tracking thread, so a slow camera never
   // holds up the editor, then tracks until stop() or the end of the source.
   void start(SourceOpener openSource, DetectorMaker makeDetector);
   // Stops tracking and lets go of the camera.
   void stop();

   bool isRunning() const;

   // Why tracking stopped on its own (no camera, no pose model), or empty.
   std::string error() const;

   // Flips the pictures left to right before tracking, as a mirror shows the person.
   void setMirrored(bool isMirrored);

   // The newest tracked picture since the last call, or nothing.
   std::optional<LiveFrame> takeLatest();

   // How many pictures were tracked per second, lately.
   double trackedPerSecond() const;

private:
   void run(const SourceOpener& openSource, const DetectorMaker& makeDetector);
   // Tracks until the end; returns what went wrong, or nothing.
   std::string trackSource(const SourceOpener& openSource, const DetectorMaker& makeDetector);
   void capture(VideoReader& source);
   void track(PoseDetector& detector);
   double secondsSinceStart() const;

   std::thread _thread;
   std::atomic<bool> _isStopping = false;
   std::atomic<bool> _isMirrored = true;
   std::atomic<double> _trackedPerSecond = 0;
   std::chrono::steady_clock::time_point _startTime;

   mutable std::mutex _mutex;
   std::condition_variable _pictureArrived;
   std::optional<Image> _waitingPicture;  // taken by the camera, not tracked yet
   double _waitingSeconds = 0;
   bool _isSourceDone = false;
   std::optional<LiveFrame> _latest;
   bool _isRunning = false;
   std::string _error;
};

// The picture flipped left to right.
Image mirrored(const Image& image);
