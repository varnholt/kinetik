#include "exporters/video_export.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "io/program_pipe.h"

namespace
{
constexpr int bytesPerPixel = 4;
// The frame rate goes to FFmpeg as a fraction in microseconds, exact enough for any frame time.
constexpr long microsecondsPerSecond = 1000000;
constexpr double microsecondsPerMillisecond = 1000.0;
constexpr std::string_view ffmpegBanner = "ffmpeg version";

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

const char* encoderOptions(VideoFormat format)
{
   // Constant quality, nearly lossless to the eye; WebM's yuva420p keeps the transparency.
   return (format == VideoFormat::WebM) ? " -c:v libvpx-vp9 -pix_fmt yuva420p -b:v 0 -crf 30 -row-mt 1 "
                                        : " -c:v libx264 -pix_fmt yuv420p -crf 18 -movflags +faststart ";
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

bool isFfmpegInstalled()
{
   return readAll(commandText("ffmpeg -version") + discardErrors()).starts_with(ffmpegBanner);
}

std::optional<std::string> saveVideoWithFfmpeg(
   const std::filesystem::path& path,
   const std::vector<Image>& frames,
   double frameMilliseconds,
   VideoFormat format,
   Rgba background
)
{
   if (frames.empty() || (frameMilliseconds <= 0))
   {
      return "There are no frames to write into " + path.string();
   }
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   const int width = evenAtLeast(frames.front().width);
   const int height = evenAtLeast(frames.front().height);
   char input[128];
   std::snprintf(
      input,
      sizeof(input),
      "ffmpeg -v error -nostdin -y -f rawvideo -pix_fmt rgba -s %dx%d -framerate %ld/%ld -i -",
      width,
      height,
      microsecondsPerSecond,
      std::lround(frameMilliseconds * microsecondsPerMillisecond)
   );
   const CommandText command = commandText(input) + commandText(encoderOptions(format)) + quoted(path) + discardOutput();
   FILE* pipe = openPipe(command, PipeDirection::Write);
   if (pipe == nullptr)
   {
      return std::string("FFmpeg could not be started");
   }
   for (const Image& frame : frames)
   {
      const Image canvas = videoFrame(frame, format, background);
      std::fwrite(canvas.pixels.data(), bytesPerPixel, canvas.pixels.size(), pipe);
   }
   const bool isEncoded = (closePipe(pipe) == 0);
   if (!isEncoded || !std::filesystem::exists(path))
   {
      return "FFmpeg could not write " + path.string();
   }
   return std::nullopt;
}
