#include "exporters/gif_export.h"

#include <gif.h>

#include <cmath>

namespace
{
constexpr int gifBitDepth = 8;
constexpr int millisecondsPerGifTick = 10;
}  // namespace

bool saveAnimatedGif(
   const std::filesystem::path& path,
   const std::vector<Image>& frames,
   const std::vector<int>& durationsMs,
   int scale,
   Rgba background
)
{
   if (frames.empty())
   {
      return false;
   }
   if (path.has_parent_path())
   {
      std::error_code ignored;
      std::filesystem::create_directories(path.parent_path(), ignored);
   }
   const int width = frames.front().width * scale;
   const int height = frames.front().height * scale;
   GifWriter writer{};
   if (!GifBegin(&writer, path.string().c_str(), width, height, 0, gifBitDepth, false))
   {
      return false;
   }
   for (size_t i = 0; i < frames.size(); ++i)
   {
      Image flat(frames[i].width, frames[i].height);
      flat.clear(background);
      blendOver(frames[i], flat, 0, 0);
      const Image big = scaledNearest(flat, scale);
      const int ticks = std::max(1, static_cast<int>(std::lround(durationsMs[i] / static_cast<double>(millisecondsPerGifTick))));
      GifWriteFrame(&writer, reinterpret_cast<const uint8_t*>(big.pixels.data()), width, height, ticks, gifBitDepth, false);
   }
   return GifEnd(&writer);
}
