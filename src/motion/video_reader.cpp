#include "motion/video_reader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

const std::vector<std::string>& videoFileKinds()
{
   static const std::vector<std::string> kinds{".mp4", ".mov", ".m4v", ".avi", ".wmv", ".mkv", ".webm", ".mpg"};
   return kinds;
}

bool isVideoFile(const std::filesystem::path& path)
{
   std::string extension = path.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return std::ranges::find(videoFileKinds(), extension) != videoFileKinds().end();
}

std::expected<std::unique_ptr<VideoReader>, std::string> openVideo(const std::filesystem::path& path, int longestSide)
{
   if (!std::filesystem::is_regular_file(path))
   {
      return std::unexpected("There is no file " + path.string());
   }
   auto system = openWithSystemDecoder(path, longestSide);
   if (system)
   {
      return system;
   }
   auto ffmpeg = openWithFfmpeg(path, longestSide);
   if (ffmpeg)
   {
      return ffmpeg;
   }
   return std::unexpected(system.error().empty() ? ffmpeg.error() : system.error() + " " + ffmpeg.error());
}

void fitFrameSize(int& width, int& height, int longestSide)
{
   const int longer = std::max(width, height);
   if ((longer > longestSide) && (longer > 0))
   {
      const double factor = static_cast<double>(longestSide) / longer;
      width = static_cast<int>(std::lround(width * factor));
      height = static_cast<int>(std::lround(height * factor));
   }
   width = std::max(2, width - (width % 2));
   height = std::max(2, height - (height % 2));
}

Image shrunkTo(const Image& image, int width, int height)
{
   if ((image.width == width) && (image.height == height))
   {
      return image;
   }
   Image result(width, height);
   for (int y = 0; y < height; ++y)
   {
      const int top = y * image.height / height;
      const int bottom = std::max(top + 1, (y + 1) * image.height / height);
      for (int x = 0; x < width; ++x)
      {
         const int left = x * image.width / width;
         const int right = std::max(left + 1, (x + 1) * image.width / width);
         int sum[4] = {};
         int count = 0;
         for (int sy = top; sy < bottom; ++sy)
         {
            for (int sx = left; sx < right; ++sx)
            {
               const Rgba& p = image.at(sx, sy);
               sum[0] += p.r;
               sum[1] += p.g;
               sum[2] += p.b;
               sum[3] += p.a;
               ++count;
            }
         }
         result.at(x, y) = {
            static_cast<uint8_t>(sum[0] / count),
            static_cast<uint8_t>(sum[1] / count),
            static_cast<uint8_t>(sum[2] / count),
            static_cast<uint8_t>(sum[3] / count),
         };
      }
   }
   return result;
}
