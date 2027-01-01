#include "exporters/smooth_exporters.h"

#include <cstdio>

#include "exporters/animated_png.h"
#include "exporters/video_export.h"
#include "io/file_bytes.h"
#include "io/sound_file.h"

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
constexpr const char* soundLeftOut = "Animated PNGs have no sound: choose MP4 or WebM to hear the events";

// The sounds of the events while a video shows `order`, its frames of one playthrough.
std::vector<SoundStart> videoSounds(const Project& project, const Animation& animation, const std::vector<int>& order, double frameMs)
{
   const std::vector<int> playthrough = animation.playbackFrames();
   std::vector<int> shownFrames;
   for (const int index : order)
   {
      shownFrames.push_back(playthrough[static_cast<size_t>(index)]);
   }
   return soundsOfPlayback(
      project.spine.rig, animation, shownFrames, frameMs, [&project](const std::string& name) { return project.soundClip(name); }
   );
}

// A file that is gone again when the export is done with it.
class TemporaryFile
{
public:
   explicit TemporaryFile(std::filesystem::path path) : _path(std::move(path))
   {
   }
   ~TemporaryFile()
   {
      std::error_code error;
      std::filesystem::remove(_path, error);
   }
   TemporaryFile(const TemporaryFile&) = delete;
   TemporaryFile& operator=(const TemporaryFile&) = delete;

   const std::filesystem::path& path() const
   {
      return _path;
   }

private:
   std::filesystem::path _path;
};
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
   const std::vector<int> order =
      videoFrameOrder(static_cast<int>(smooth.frames.size()), smooth.frameMilliseconds, job.settings().videoSeconds, isPlayedOnce);
   for (const int index : order)
   {
      frames.push_back(&smooth.frames[static_cast<size_t>(index)]);
   }
   const auto path = job.folder() / "video" / (animation.name + std::string(format->extension));
   const std::vector<SoundStart> sounds = videoSounds(job.project(), animation, order, smooth.frameMilliseconds);
   if (!format->needsFfmpeg)
   {
      if (!sounds.empty())
      {
         job.addNote(soundLeftOut);
      }
      job.record(saveAnimatedPng(path, frames, smooth.frameMilliseconds), path);
      return;
   }
   const TemporaryFile soundFile(job.folder() / "video" / (animation.name + ".sound.wav"));
   if (!sounds.empty())
   {
      const double seconds = static_cast<double>(order.size()) * smooth.frameMilliseconds / millisecondsPerSecond;
      if (!writeFileBytes(soundFile.path(), wavFile(mixSounds(sounds, seconds))))
      {
         job.addError("The sound of " + animation.name + " could not be written");
         return;
      }
   }
   const auto error = saveVideoWithFfmpeg(
      path, frames, smooth.frameMilliseconds, format->format, job.settings().gifBackground, sounds.empty() ? nullptr : &soundFile.path()
   );
   if (error)
   {
      job.addError(*error);
      return;
   }
   job.record(true, path);
}
