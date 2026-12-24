#include "exporters/gif_export.h"

#include <gif.h>

#include <cmath>

namespace
{
constexpr int gifBitDepth = 8;
constexpr int millisecondsPerGifTick = 10;
// gif.h adds the block that makes viewers loop the animation forever only when GifBegin gets a
// delay other than 0. Each frame still carries its own delay.
constexpr uint32_t loopForeverDelay = 1;

// GifWriteFrame without dithering, but with a palette that starts out zeroed: gif.h leaves the
// entries of a frame with few colours unset, so stack garbage went into the file and the same
// export gave different bytes each time.
void writeFrame(GifWriter& writer, const uint8_t* image, uint32_t width, uint32_t height, uint32_t delay)
{
   const uint8_t* previous = writer.firstFrame ? nullptr : writer.oldImage;
   writer.firstFrame = false;
   GifPalette palette{};
   GifMakePalette(previous, image, width, height, gifBitDepth, false, &palette);
   GifThresholdImage(previous, image, writer.oldImage, width, height, &palette);
   GifWriteLzwImage(writer.f, writer.oldImage, 0, 0, width, height, delay, &palette);
}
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
   if (!GifBegin(&writer, path.string().c_str(), width, height, loopForeverDelay, gifBitDepth, false))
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
      writeFrame(writer, reinterpret_cast<const uint8_t*>(big.pixels.data()), width, height, ticks);
   }
   return GifEnd(&writer);
}
