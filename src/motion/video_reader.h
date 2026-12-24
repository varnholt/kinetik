#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/image.h"

// Reads the frames of a video file one after another, turned upright (phones store portrait
// videos lying on their side) and scaled down for tracking.

struct VideoInfo
{
   int width = 0;  // of the frames handed out
   int height = 0;
   double framesPerSecond = 0;
   double durationSeconds = 0;
};

class VideoReader
{
public:
   virtual ~VideoReader() = default;

   virtual const VideoInfo& info() const = 0;

   // The next frame, or nothing at the end of the video.
   virtual std::optional<Image> nextFrame() = 0;
};

// The extensions of the file types people film with (.mp4, .mov, .webm, ...).
const std::vector<std::string>& videoFileKinds();

// True for the file types people film with, by their extension.
bool isVideoFile(const std::filesystem::path& path);

// Opens a video with the system's own decoder where there is one (Windows), else with FFmpeg
// if it is installed. Frames are scaled so their longer side is at most `longestSide`.
std::expected<std::unique_ptr<VideoReader>, std::string> openVideo(const std::filesystem::path& path, int longestSide);

// The ways of reading video, each in its own file; an empty error means "not on this system".
std::expected<std::unique_ptr<VideoReader>, std::string> openWithSystemDecoder(const std::filesystem::path& path, int longestSide);
std::expected<std::unique_ptr<VideoReader>, std::string> openWithFfmpeg(const std::filesystem::path& path, int longestSide);

// The frame size that fits `width` x `height` into `longestSide`, never larger than the original.
// Even sizes, as video scalers want them.
void fitFrameSize(int& width, int& height, int longestSide);

// Turns an image clockwise by 0, 90, 180 or 270 degrees: phones store portrait videos lying on
// their side, with a note to turn them a quarter.
Image turnedClockwise(const Image& image, int degrees);

// Shrinks an image by averaging the pixels that fall into each target pixel.
Image shrunkTo(const Image& image, int width, int height);
