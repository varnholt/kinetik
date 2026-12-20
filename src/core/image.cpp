#include "core/image.h"

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>

namespace
{
constexpr int bytesPerPixel = 4;  // RGBA8
}  // namespace

Image::Image(int w, int h) : width(w), height(h), pixels(static_cast<size_t>(w) * h)
{
}

void Image::clear(Rgba color)
{
   std::fill(pixels.begin(), pixels.end(), color);
}

namespace
{
// Takes over pixels returned by stb_image (loaded as 4 channels) and frees them.
std::optional<Image> takeStbPixels(unsigned char* data, int w, int h)
{
   if (data == nullptr)
   {
      return std::nullopt;
   }
   Image image(w, h);
   std::copy_n(reinterpret_cast<const Rgba*>(data), image.pixels.size(), image.pixels.begin());
   stbi_image_free(data);
   return image;
}
}  // namespace

std::optional<Image> loadPng(const std::filesystem::path& path)
{
   int w = 0;
   int h = 0;
   int channels = 0;
   unsigned char* data = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
   return takeStbPixels(data, w, h);
}

std::optional<Image> decodeImage(const unsigned char* bytes, std::size_t size)
{
   int w = 0;
   int h = 0;
   int channels = 0;
   unsigned char* data = stbi_load_from_memory(bytes, static_cast<int>(size), &w, &h, &channels, 4);
   return takeStbPixels(data, w, h);
}

bool savePng(const Image& image, const std::filesystem::path& path)
{
   if (path.has_parent_path())
   {
      std::error_code ignored;
      std::filesystem::create_directories(path.parent_path(), ignored);
   }
   return stbi_write_png(
             path.string().c_str(), image.width, image.height, bytesPerPixel, image.pixels.data(), image.width * bytesPerPixel
          ) != 0;
}

std::string pngBytes(const Image& image)
{
   std::string bytes;
   const auto append = [](void* context, void* data, int size)
   { static_cast<std::string*>(context)->append(static_cast<const char*>(data), static_cast<size_t>(size)); };
   stbi_write_png_to_func(append, &bytes, image.width, image.height, bytesPerPixel, image.pixels.data(), image.width * bytesPerPixel);
   return bytes;
}

void blit(const Image& source, Image& target, int x, int y)
{
   for (int sy = 0; sy < source.height; ++sy)
   {
      const int ty = y + sy;
      if ((ty < 0) || (ty >= target.height))
      {
         continue;
      }
      for (int sx = 0; sx < source.width; ++sx)
      {
         const int tx = x + sx;
         if ((tx >= 0) && (tx < target.width))
         {
            target.at(tx, ty) = source.at(sx, sy);
         }
      }
   }
}

void blendOver(const Image& source, Image& target, int x, int y)
{
   for (int sy = 0; sy < source.height; ++sy)
   {
      const int ty = y + sy;
      if ((ty < 0) || (ty >= target.height))
      {
         continue;
      }
      for (int sx = 0; sx < source.width; ++sx)
      {
         const int tx = x + sx;
         if ((tx < 0) || (tx >= target.width))
         {
            continue;
         }
         const Rgba& s = source.at(sx, sy);
         if (s.a == 0)
         {
            continue;
         }
         Rgba& t = target.at(tx, ty);
         const float sa = s.a / 255.0f;
         const float ta = t.a / 255.0f;
         const float outA = sa + ta * (1.0f - sa);
         auto mix = [&](uint8_t sc, uint8_t tc)
         { return static_cast<uint8_t>(std::clamp((sc * sa + tc * ta * (1.0f - sa)) / std::max(outA, 1e-6f), 0.0f, 255.0f) + 0.5f); };
         t = {mix(s.r, t.r), mix(s.g, t.g), mix(s.b, t.b), static_cast<uint8_t>(outA * 255.0f + 0.5f)};
      }
   }
}

Image mirroredHorizontally(const Image& image)
{
   Image result(image.width, image.height);
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         result.at(image.width - 1 - x, y) = image.at(x, y);
      }
   }
   return result;
}

Image scaledNearest(const Image& image, int factor)
{
   Image result(image.width * factor, image.height * factor);
   for (int y = 0; y < result.height; ++y)
   {
      for (int x = 0; x < result.width; ++x)
      {
         result.at(x, y) = image.at(x / factor, y / factor);
      }
   }
   return result;
}

Image scaledDownAveraged(const Image& image, int factor)
{
   Image result(image.width / factor, image.height / factor);
   const int blockArea = factor * factor;
   for (int y = 0; y < result.height; ++y)
   {
      for (int x = 0; x < result.width; ++x)
      {
         int red = 0;
         int green = 0;
         int blue = 0;
         int alpha = 0;
         for (int by = 0; by < factor; ++by)
         {
            for (int bx = 0; bx < factor; ++bx)
            {
               const Rgba& pixel = image.at(x * factor + bx, y * factor + by);
               red += pixel.r * pixel.a;
               green += pixel.g * pixel.a;
               blue += pixel.b * pixel.a;
               alpha += pixel.a;
            }
         }
         if (alpha == 0)
         {
            continue;
         }
         result.at(x, y) = {
            static_cast<uint8_t>(red / alpha),
            static_cast<uint8_t>(green / alpha),
            static_cast<uint8_t>(blue / alpha),
            static_cast<uint8_t>(alpha / blockArea)
         };
      }
   }
   return result;
}

Image cropped(const Image& image, int x, int y, int w, int h)
{
   Image result(w, h);
   for (int ry = 0; ry < h; ++ry)
   {
      for (int rx = 0; rx < w; ++rx)
      {
         const int sx = x + rx;
         const int sy = y + ry;
         if ((sx >= 0) && (sy >= 0) && (sx < image.width) && (sy < image.height))
         {
            result.at(rx, ry) = image.at(sx, sy);
         }
      }
   }
   return result;
}
