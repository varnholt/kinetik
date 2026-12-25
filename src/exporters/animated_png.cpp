#include "exporters/animated_png.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "io/crc32.h"
#include "io/file_bytes.h"

namespace
{
using Bytes = std::vector<uint8_t>;

constexpr std::array<uint8_t, 8> pngSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
constexpr size_t chunkHeaderBytes = 8;  // length and type
constexpr size_t chunkCrcBytes = 4;
constexpr uint16_t millisecondsDenominator = 1000;
constexpr uint8_t clearAfterShowing = 1;  // the frame's area is cleared before the next frame
constexpr uint8_t replaceArea = 0;        // a frame replaces what was there, transparency included

void append32(Bytes& bytes, uint32_t value)
{
   for (int shift = 24; shift >= 0; shift -= 8)
   {
      bytes.push_back(static_cast<uint8_t>(value >> shift));
   }
}

void append16(Bytes& bytes, uint16_t value)
{
   bytes.push_back(static_cast<uint8_t>(value >> 8));
   bytes.push_back(static_cast<uint8_t>(value));
}

uint32_t read32(const Bytes& bytes, size_t at)
{
   return (uint32_t{bytes[at]} << 24) | (uint32_t{bytes[at + 1]} << 16) | (uint32_t{bytes[at + 2]} << 8) | uint32_t{bytes[at + 3]};
}

void appendChunk(Bytes& file, std::string_view type, const Bytes& data)
{
   append32(file, static_cast<uint32_t>(data.size()));
   file.insert(file.end(), type.begin(), type.end());
   file.insert(file.end(), data.begin(), data.end());
   const std::span<const uint8_t> typeBytes(reinterpret_cast<const uint8_t*>(type.data()), type.size());
   append32(file, crc32(data, crc32(typeBytes)));  // a chunk's checksum covers its type and data
}

// A still PNG of the frame.
Bytes encodedPng(const Image& image)
{
   const std::string png = pngBytes(image);
   return Bytes(png.begin(), png.end());
}

// The data of every chunk of `type` in a PNG, joined.
Bytes chunkData(const Bytes& png, std::string_view type)
{
   Bytes data;
   size_t at = pngSignature.size();
   while (at + chunkHeaderBytes <= png.size())
   {
      const uint32_t length = read32(png, at);
      const std::string_view chunkType(reinterpret_cast<const char*>(&png[at + 4]), 4);
      const size_t begin = at + chunkHeaderBytes;
      if (begin + length > png.size())
      {
         break;
      }
      if (chunkType == type)
      {
         data.insert(
            data.end(), png.begin() + static_cast<std::ptrdiff_t>(begin), png.begin() + static_cast<std::ptrdiff_t>(begin + length)
         );
      }
      at = begin + length + chunkCrcBytes;
   }
   return data;
}

Bytes frameControl(uint32_t sequence, const Image& frame, double frameMilliseconds)
{
   Bytes data;
   append32(data, sequence);
   append32(data, static_cast<uint32_t>(frame.width));
   append32(data, static_cast<uint32_t>(frame.height));
   append32(data, 0);  // x offset
   append32(data, 0);  // y offset
   append16(data, static_cast<uint16_t>(std::lround(frameMilliseconds)));
   append16(data, millisecondsDenominator);
   data.push_back(clearAfterShowing);
   data.push_back(replaceArea);
   return data;
}
}  // namespace

bool saveAnimatedPng(const std::filesystem::path& path, const std::vector<Image>& frames, double frameMilliseconds)
{
   std::vector<const Image*> pointers;
   for (const Image& frame : frames)
   {
      pointers.push_back(&frame);
   }
   return saveAnimatedPng(path, pointers, frameMilliseconds);
}

bool saveAnimatedPng(const std::filesystem::path& path, const std::vector<const Image*>& frames, double frameMilliseconds)
{
   if (frames.empty())
   {
      return false;
   }
   const Bytes first = encodedPng(*frames.front());
   Bytes file(pngSignature.begin(), pngSignature.end());
   appendChunk(file, "IHDR", chunkData(first, "IHDR"));
   Bytes animationControl;
   append32(animationControl, static_cast<uint32_t>(frames.size()));
   append32(animationControl, 0);  // loop forever
   appendChunk(file, "acTL", animationControl);
   uint32_t sequence = 0;
   for (size_t i = 0; i < frames.size(); ++i)
   {
      appendChunk(file, "fcTL", frameControl(sequence++, *frames[i], frameMilliseconds));
      const Bytes pixels = chunkData((i == 0) ? first : encodedPng(*frames[i]), "IDAT");
      if (i == 0)
      {
         appendChunk(file, "IDAT", pixels);
         continue;
      }
      Bytes frameData;
      append32(frameData, sequence++);
      frameData.insert(frameData.end(), pixels.begin(), pixels.end());
      appendChunk(file, "fdAT", frameData);
   }
   appendChunk(file, "IEND", {});

   return writeFileBytes(path, file);
}
