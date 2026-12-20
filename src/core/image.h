#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct Rgba
{
   uint8_t r{};
   uint8_t g{};
   uint8_t b{};
   uint8_t a{};

   friend bool operator==(const Rgba&, const Rgba&) = default;
};

// Straight-alpha RGBA8 image, rows top to bottom.
struct Image
{
   int width = 0;
   int height = 0;
   std::vector<Rgba> pixels;

   Image() = default;
   Image(int w, int h);

   bool isEmpty() const
   {
      return (width == 0) || (height == 0);
   }

   Rgba& at(int x, int y)
   {
      return pixels[static_cast<size_t>(y) * width + x];
   }

   const Rgba& at(int x, int y) const
   {
      return pixels[static_cast<size_t>(y) * width + x];
   }

   void clear(Rgba color = {});
};

std::optional<Image> loadPng(const std::filesystem::path& path);
// Decodes an image held in memory, including PNG resources and JPEG camera frames.
std::optional<Image> decodeImage(const unsigned char* bytes, std::size_t size);
inline std::optional<Image> decodePng(const unsigned char* bytes, std::size_t size)
{
   return decodeImage(bytes, size);
}
bool savePng(const Image& image, const std::filesystem::path& path);
// The bytes of a PNG file of the image, as savePng would write them.
std::string pngBytes(const Image& image);

// Copies `source` into `target` at (x, y); pixels outside the target are dropped.
void blit(const Image& source, Image& target, int x, int y);

// Draws `source` over `target` at (x, y) with alpha blending.
void blendOver(const Image& source, Image& target, int x, int y);

Image mirroredHorizontally(const Image& image);
Image scaledNearest(const Image& image, int factor);
// Shrinks by a whole factor; each pixel is the average of the block it covers, weighted by alpha
// so transparent pixels do not darken the edges.
Image scaledDownAveraged(const Image& image, int factor);
Image cropped(const Image& image, int x, int y, int w, int h);
