#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/image.h"

// Video files of smooth frames. MP4 and WebM are written by FFmpeg, a free program Kinetik runs
// when it is installed; animated PNGs need nothing extra.

enum class VideoFormat
{
   Mp4,          // plays everywhere; drawn over the background colour
   WebM,         // keeps transparency
   AnimatedPng,  // keeps transparency, needs no FFmpeg
};

struct VideoFormatInfo
{
   VideoFormat format;
   std::string_view name;  // in the project file: "mp4"
   std::string_view label;
   std::string_view extension;
   bool needsFfmpeg;
};

const std::vector<VideoFormatInfo>& videoFormats();

// The format with this name; MP4 for an unknown one.
const VideoFormatInfo& videoFormatNamed(std::string_view name);

// True if the `ffmpeg` program can be run.
bool isFfmpegInstalled();

// The frames a video shows, as indices into one playthrough of `frameCount` frames: the
// playthrough once (`seconds` 0), or repeated until the video lasts `seconds`, rounded up to whole
// frames and never shorter than one playthrough. An animation that plays once holds its last frame
// for the rest of the time instead of starting over.
std::vector<int> videoFrameOrder(int frameCount, double frameMilliseconds, double seconds, bool isPlayedOnce);

// Writes the frames with FFmpeg; MP4 frames are drawn over `background`. `sound`, when not null, is
// a WAV file that plays along. The error, if any.
std::optional<std::string> saveVideoWithFfmpeg(
   const std::filesystem::path& path,
   const std::vector<const Image*>& frames,
   double frameMilliseconds,
   VideoFormat format,
   Rgba background,
   const std::filesystem::path* sound = nullptr
);
