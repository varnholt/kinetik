#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "motion/video_reader.h"

// Reads video through the `ffmpeg` and `ffprobe` programs when they are installed: Kinetik then
// needs no video library of its own, on any system.

namespace
{
constexpr int bytesPerPixel = 4;
constexpr double quarterTurn = 90.0;
constexpr double fullTurn = 360.0;
constexpr size_t readChunk = 4096;

#ifdef _WIN32
using CommandText = std::wstring;
constexpr const wchar_t* discardErrors = L" 2>NUL";

CommandText quoted(const std::filesystem::path& path)
{
   return L"\"" + path.wstring() + L"\"";
}

CommandText commandText(const char* text)
{
   return CommandText(text, text + std::char_traits<char>::length(text));
}

FILE* openPipe(const CommandText& command)
{
   return _wpopen(command.c_str(), L"rb");
}

void closePipe(FILE* pipe)
{
   _pclose(pipe);
}
#else
using CommandText = std::string;
constexpr const char* discardErrors = " 2>/dev/null";

CommandText quoted(const std::filesystem::path& path)
{
   std::string text = "'";
   for (const char c : path.string())
   {
      text += (c == '\'') ? std::string("'\\''") : std::string(1, c);
   }
   return text + "'";
}

CommandText commandText(const char* text)
{
   return text;
}

FILE* openPipe(const CommandText& command)
{
   return popen(command.c_str(), "r");
}

void closePipe(FILE* pipe)
{
   pclose(pipe);
}
#endif

std::string readAll(const CommandText& command)
{
   FILE* pipe = openPipe(command);
   if (pipe == nullptr)
   {
      return {};
   }
   std::string text;
   char buffer[readChunk];
   for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0;)
   {
      text.append(buffer, n);
   }
   closePipe(pipe);
   return text;
}

double parseRate(const std::string& rate)
{
   int numerator = 0;
   int denominator = 0;
   if ((std::sscanf(rate.c_str(), "%d/%d", &numerator, &denominator) == 2) && (denominator > 0))
   {
      return static_cast<double>(numerator) / denominator;
   }
   return 0;
}

double numberIn(const nlohmann::json& object, const char* key)
{
   if (!object.contains(key))
   {
      return 0;
   }
   const nlohmann::json& value = object[key];
   return value.is_string() ? std::atof(value.get<std::string>().c_str()) : value.get<double>();
}

// Phones record portrait videos as landscape with a note to turn them a quarter.
bool isTurnedQuarter(const nlohmann::json& stream)
{
   double rotation = 0;
   if (stream.contains("side_data_list"))
   {
      for (const nlohmann::json& data : stream["side_data_list"])
      {
         rotation = (rotation != 0) ? rotation : numberIn(data, "rotation");
      }
   }
   if ((rotation == 0) && stream.contains("tags"))
   {
      rotation = numberIn(stream["tags"], "rotate");
   }
   const double turns = std::fmod(std::abs(rotation), fullTurn);
   return (turns == quarterTurn) || (turns == fullTurn - quarterTurn);
}

std::optional<VideoInfo> probe(const std::filesystem::path& path)
{
   const CommandText command = commandText(
                                  "ffprobe -v error -select_streams v:0 -show_entries "
                                  "stream=width,height,avg_frame_rate,r_frame_rate,duration:stream_side_data=rotation:stream_tags=rotate:"
                                  "format=duration -of json "
                               ) +
                               quoted(path) + discardErrors;
   const nlohmann::json json = nlohmann::json::parse(readAll(command), nullptr, false);
   if (json.is_discarded() || !json.contains("streams") || json["streams"].empty())
   {
      return std::nullopt;
   }
   const nlohmann::json& stream = json["streams"][0];
   VideoInfo info;
   info.width = static_cast<int>(numberIn(stream, "width"));
   info.height = static_cast<int>(numberIn(stream, "height"));
   if (isTurnedQuarter(stream))
   {
      std::swap(info.width, info.height);
   }
   info.framesPerSecond = parseRate(stream.value("avg_frame_rate", ""));
   if (info.framesPerSecond <= 0)
   {
      info.framesPerSecond = parseRate(stream.value("r_frame_rate", ""));
   }
   info.durationSeconds = numberIn(stream, "duration");
   if ((info.durationSeconds <= 0) && json.contains("format"))
   {
      info.durationSeconds = numberIn(json["format"], "duration");
   }
   if ((info.width <= 0) || (info.height <= 0) || (info.framesPerSecond <= 0))
   {
      return std::nullopt;
   }
   return info;
}

class FfmpegReader : public VideoReader
{
public:
   FfmpegReader(FILE* pipe, VideoInfo info) : _pipe(pipe), _info(info)
   {
   }

   ~FfmpegReader() override
   {
      closePipe(_pipe);
   }

   FfmpegReader(const FfmpegReader&) = delete;
   FfmpegReader& operator=(const FfmpegReader&) = delete;

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      Image frame(_info.width, _info.height);
      const size_t bytes = frame.pixels.size() * bytesPerPixel;
      if (std::fread(frame.pixels.data(), 1, bytes, _pipe) != bytes)
      {
         return std::nullopt;
      }
      return frame;
   }

private:
   FILE* _pipe;
   VideoInfo _info;
};
}  // namespace

std::expected<std::unique_ptr<VideoReader>, std::string> openWithFfmpeg(const std::filesystem::path& path, int longestSide)
{
   auto info = probe(path);
   if (!info)
   {
      return std::unexpected(
         "Kinetik could not read this video. On this system it reads videos with FFmpeg: install it (ffmpeg.org) so that "
         "ffmpeg and ffprobe can be run, then try again."
      );
   }
   fitFrameSize(info->width, info->height, longestSide);
   const std::string scale = "scale=" + std::to_string(info->width) + ":" + std::to_string(info->height);
   const CommandText command = commandText("ffmpeg -v error -nostdin -i ") + quoted(path) + commandText(" -vf ") +
                               commandText(scale.c_str()) + commandText(" -f rawvideo -pix_fmt rgba -") + discardErrors;
   FILE* pipe = openPipe(command);
   if (pipe == nullptr)
   {
      return std::unexpected("FFmpeg could not be started.");
   }
   return std::make_unique<FfmpegReader>(pipe, *info);
}
