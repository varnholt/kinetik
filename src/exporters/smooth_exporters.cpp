#include "exporters/smooth_exporters.h"

#include <cstdio>

#include "exporters/animated_png.h"
#include "exporters/video_export.h"

namespace
{
constexpr const char* ffmpegMissing =
   "FFmpeg is not installed, so the videos are animated PNGs. Install FFmpeg (free, ffmpeg.org) for MP4 and WebM.";

// Four digits from 0000, as video editors expect image sequences.
std::string sequenceFileName(const std::string& name, int index)
{
   char number[16];
   std::snprintf(number, sizeof(number), "_%04d.png", index);
   return name + number;
}
}  // namespace

std::string_view PngSequenceExporter::id() const
{
   return "sequence";
}

std::string_view PngSequenceExporter::label() const
{
   return "PNG sequence per animation";
}

std::vector<std::string_view> PngSequenceExporter::fileKinds() const
{
   return {".png"};
}

OutputStyle PngSequenceExporter::style() const
{
   return OutputStyle::Smooth;
}

bool PngSequenceExporter::isChosen(const ExportSettings& settings) const
{
   return settings.pngSequences;
}

void PngSequenceExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.pngSequences = isChosen;
}

void PngSequenceExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   const SmoothFrames& smooth = job.smoothFrames(animation);
   for (size_t i = 0; i < smooth.frames.size(); ++i)
   {
      job.writePng(smooth.frames[i], job.folder() / "sequence" / animation.name / sequenceFileName(animation.name, static_cast<int>(i)));
   }
}

std::string_view VideoExporter::id() const
{
   return "video";
}

std::string_view VideoExporter::label() const
{
   return "Video per animation";
}

std::vector<std::string_view> VideoExporter::fileKinds() const
{
   std::vector<std::string_view> kinds;
   for (const VideoFormatInfo& format : videoFormats())
   {
      kinds.push_back(format.extension);
   }
   return kinds;
}

OutputStyle VideoExporter::style() const
{
   return OutputStyle::Smooth;
}

bool VideoExporter::isChosen(const ExportSettings& settings) const
{
   return settings.videos;
}

void VideoExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.videos = isChosen;
}

void VideoExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   const VideoFormatInfo* format = &videoFormatNamed(job.settings().videoFormat);
   if (format->needsFfmpeg && !isFfmpegInstalled())
   {
      job.addNote(ffmpegMissing);
      format = &videoFormatNamed("apng");
   }
   const SmoothFrames& smooth = job.smoothFrames(animation);
   std::vector<const Image*> frames;
   const bool isPlayedOnce = (animation.loopMode == LoopMode::Once);
   for (const int index :
        videoFrameOrder(static_cast<int>(smooth.frames.size()), smooth.frameMilliseconds, job.settings().videoSeconds, isPlayedOnce))
   {
      frames.push_back(&smooth.frames[static_cast<size_t>(index)]);
   }
   const auto path = job.folder() / "video" / (animation.name + std::string(format->extension));
   if (!format->needsFfmpeg)
   {
      job.record(saveAnimatedPng(path, frames, smooth.frameMilliseconds), path);
      return;
   }
   const auto error = saveVideoWithFfmpeg(path, frames, smooth.frameMilliseconds, format->format, job.settings().gifBackground);
   if (error)
   {
      job.addError(*error);
      return;
   }
   job.record(true, path);
}
