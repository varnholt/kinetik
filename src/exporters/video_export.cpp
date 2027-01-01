#include "exporters/video_export.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/animation.h"
#include "io/program_pipe.h"

namespace
{
constexpr int bytesPerPixel = 4;
// The frame rate goes to FFmpeg as a fraction in microseconds, exact enough for any frame time.
constexpr long microsecondsPerSecond = 1000000;
constexpr double microsecondsPerMillisecond = 1000.0;
constexpr std::string_view ffmpegBanner = "ffmpeg version";
// A rounding error under a whole frame adds none: 10 s at 1/12 s per frame are 120 frames, not 121.
constexpr double frameRoundingSlack = 1e-6;

// Video encoders want even sizes; the extra row or column stays transparent.
int evenAtLeast(int size)
{
   return size + (size % 2);
}

Image videoFrame(const Image& frame, VideoFormat format, Rgba background)
{
   Image canvas(evenAtLeast(frame.width), evenAtLeast(frame.height));
   if (format == VideoFormat::Mp4)
   {
      canvas.clear(background);
      blendOver(frame, canvas, 0, 0);
   }
   else
   {
      blit(frame, canvas, 0, 0);
   }
   return canvas;
}

// The FFmpeg that ships with Kinetik is the LGPL build, which has no x264; it writes MP4 with
// OpenH264 instead. An installed FFmpeg usually has x264.
bool hasX264()
{
   static const bool hasIt =
      readAll(programCommand("ffmpeg") + commandText(" -hide_banner -encoders") + discardErrors()).find(" libx264 ") != std::string::npos;
   return hasIt;
}

const char* encoderOptions(VideoFormat format)
{
   // Constant quality, nearly lossless to the eye; WebM's yuva420p keeps the transparency.
   if (format == VideoFormat::WebM)
   {
      return " -c:v libvpx-vp9 -pix_fmt yuva420p -b:v 0 -crf 30 -row-mt 1 ";
   }
   // OpenH264 has no constant quality: a high bit rate keeps the sprites sharp.
   return hasX264() ? " -c:v libx264 -pix_fmt yuv420p -crf 18 -movflags +faststart "
                    : " -c:v libopenh264 -pix_fmt yuv420p -b:v 20M -movflags +faststart ";
}
// The sound as a second input, and how each kind of video stores it.
CommandText soundInput(const std::filesystem::path* sound)
{
   return (sound == nullptr) ? CommandText{} : (commandText(" -i ") + quoted(*sound) + commandText(" -map 0:v -map 1:a"));
}

const char* soundEncoderOptions(VideoFormat format)
{
   return (format == VideoFormat::WebM) ? " -c:a libopus -b:a 128k " : " -c:a aac -b:a 192k ";
}
}  // namespace

const std::vector<VideoFormatInfo>& videoFormats()
{
   static const std::vector<VideoFormatInfo> formats{
      {VideoFormat::Mp4, "mp4", "MP4 (plays everywhere)", ".mp4", true},
      {VideoFormat::WebM, "webm", "WebM (transparent)", ".webm", true},
      {VideoFormat::AnimatedPng, "apng", "Animated PNG (transparent)", ".png", false},
   };
   return formats;
}

const VideoFormatInfo& videoFormatNamed(std::string_view name)
{
   const auto& formats = videoFormats();
   const auto it = std::ranges::find(formats, name, &VideoFormatInfo::name);
   return (it == formats.end()) ? formats.front() : *it;
}

std::vector<int> videoFrameOrder(int frameCount, double frameMilliseconds, double seconds, bool isPlayedOnce)
{
   if (frameCount <= 0)
   {
      return {};
   }
   const int framesForLength = ((seconds > 0) && (frameMilliseconds > 0))
                                  ? static_cast<int>(std::ceil((seconds * millisecondsPerSecond / frameMilliseconds) - frameRoundingSlack))
                                  : 0;
   const int length = std::max(frameCount, framesForLength);
   std::vector<int> order;
   order.reserve(static_cast<size_t>(length));
   for (int i = 0; i < length; ++i)
   {
      order.push_back(isPlayedOnce ? std::min(i, frameCount - 1) : (i % frameCount));
   }
   return order;
}

bool isFfmpegInstalled()
{
   return readAll(programCommand("ffmpeg") + commandText(" -version") + discardErrors()).starts_with(ffmpegBanner);
}

std::optional<std::string> saveVideoWithFfmpeg(
   const std::filesystem::path& path,
   const std::vector<const Image*>& frames,
   double frameMilliseconds,
   VideoFormat format,
   Rgba background,
   const std::filesystem::path* sound
)
{
   if (frames.empty() || (frameMilliseconds <= 0))
   {
      return "There are no frames to write into " + path.string();
   }
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   const int width = evenAtLeast(frames.front()->width);
   const int height = evenAtLeast(frames.front()->height);
   char input[128];
   std::snprintf(
      input,
      sizeof(input),
      " -v error -nostdin -y -f rawvideo -pix_fmt rgba -s %dx%d -framerate %ld/%ld -i -",
      width,
      height,
      microsecondsPerSecond,
      std::lround(frameMilliseconds * microsecondsPerMillisecond)
   );
   const CommandText command = programCommand("ffmpeg") + commandText(input) + soundInput(sound) + commandText(encoderOptions(format)) +
                               commandText((sound == nullptr) ? "" : soundEncoderOptions(format)) + quoted(path) + discardOutput();
   FILE* pipe = openPipe(command, PipeDirection::Write);
   if (pipe == nullptr)
   {
      return std::string("FFmpeg could not be started");
   }
   for (const Image* frame : frames)
   {
      const Image canvas = videoFrame(*frame, format, background);
      std::fwrite(canvas.pixels.data(), bytesPerPixel, canvas.pixels.size(), pipe);
   }
   const bool isEncoded = (closePipe(pipe) == 0);
   if (!isEncoded || !std::filesystem::exists(path))
   {
      return "FFmpeg could not write " + path.string();
   }
   return std::nullopt;
}
