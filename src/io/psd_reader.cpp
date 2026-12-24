#include "io/psd_reader.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>

#include <stb_image.h>

#include "io/byte_reader.h"

namespace
{
constexpr uint16_t supportedVersion = 1;  // 2 is the large document format (PSB)
constexpr uint16_t grayscaleMode = 1;
constexpr uint16_t rgbMode = 3;
constexpr uint16_t cmykMode = 4;
constexpr size_t headerReservedBytes = 6;
constexpr uint8_t hiddenFlag = 0x02;
constexpr size_t layerNameAlignment = 4;
constexpr size_t extraBlockHeaderBytes = 12;  // signature, key, length
constexpr uint16_t rawCompression = 0;
constexpr uint16_t rleCompression = 1;
constexpr uint16_t zipCompression = 2;
constexpr uint16_t zipPredictedCompression = 3;  // each sample stored as the difference to the one before
constexpr size_t compressionBytes = 2;
constexpr int maxByte = 255;
constexpr int bytesPer16BitSample = 2;

// Channel ids in a layer record: colour channels count up from 0 (red, green, blue; cyan,
// magenta, yellow, black; or one grey), transparency is -1, masks (-2, -3) are skipped.
constexpr int16_t alphaChannel = -1;

// 16-bit files keep their layers in an extra block at the end of the layer section.
constexpr const char* sixteenBitLayersKey = "Lr16";

// How the file stores its pixels: the colour mode and the bits of each sample.
struct PixelFormat
{
   uint16_t mode = rgbMode;
   uint16_t depth = 8;

   int colorChannels() const
   {
      switch (mode)
      {
         case grayscaleMode:
            return 1;
         case cmykMode:
            return 4;
         default:
            return 3;
      }
   }

   size_t bytesPerSample() const
   {
      return depth / 8;
   }
};

// The kinds of group marker a layer can be ("lsct" block). Records are stored bottom to top,
// so a group's end marker comes first and its folder record, which holds the name, last.
enum class SectionType : uint32_t
{
   Layer = 0,
   OpenFolder = 1,
   ClosedFolder = 2,
   GroupEnd = 3
};

struct ChannelInfo
{
   int16_t id = 0;
   uint32_t length = 0;
};

struct LayerRecord
{
   int top = 0;
   int left = 0;
   int bottom = 0;
   int right = 0;
   std::vector<ChannelInfo> channels;
   uint8_t opacity = 255;
   bool isVisible = true;
   std::string name;
   SectionType section = SectionType::Layer;
   Image image;

   int width() const
   {
      return right - left;
   }

   int height() const
   {
      return bottom - top;
   }
};

void appendUtf8(std::string& out, uint32_t codePoint)
{
   if (codePoint < 0x80)
   {
      out += static_cast<char>(codePoint);
   }
   else if (codePoint < 0x800)
   {
      out += static_cast<char>(0xC0 | (codePoint >> 6));
      out += static_cast<char>(0x80 | (codePoint & 0x3F));
   }
   else if (codePoint < 0x10000)
   {
      out += static_cast<char>(0xE0 | (codePoint >> 12));
      out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (codePoint & 0x3F));
   }
   else
   {
      out += static_cast<char>(0xF0 | (codePoint >> 18));
      out += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (codePoint & 0x3F));
   }
}

// The full layer name ("luni" block): UTF-16, where the record's own name is cut to 31 bytes.
std::string readUnicodeName(ByteReader& in)
{
   constexpr uint32_t highSurrogateFirst = 0xD800;
   constexpr uint32_t lowSurrogateFirst = 0xDC00;
   constexpr uint32_t surrogateEnd = 0xE000;
   constexpr uint32_t supplementaryFirst = 0x10000;
   constexpr int surrogateShift = 10;
   const uint32_t count = in.u32();
   std::string name;
   for (uint32_t i = 0; (i < count) && !in.hasFailed(); ++i)
   {
      uint32_t unit = in.u16();
      if ((unit >= highSurrogateFirst) && (unit < lowSurrogateFirst) && (i + 1 < count))
      {
         const uint32_t low = in.u16();
         ++i;
         unit = supplementaryFirst + ((unit - highSurrogateFirst) << surrogateShift) + (low - lowSurrogateFirst);
      }
      else if ((unit >= lowSurrogateFirst) && (unit < surrogateEnd))
      {
         continue;
      }
      if (unit != 0)
      {
         appendUtf8(name, unit);
      }
   }
   return name;
}

void readExtraBlocks(ByteReader& in, size_t end, LayerRecord& layer)
{
   while (in.position() + extraBlockHeaderBytes <= end)
   {
      in.skip(4);  // "8BIM" or "8B64"
      const std::string key = in.text(4);
      const uint32_t length = in.u32();
      const size_t dataStart = in.position();
      if (dataStart + length > end)
      {
         return;
      }
      if (key == "luni")
      {
         layer.name = readUnicodeName(in);
      }
      else if ((key == "lsct") || (key == "lsdk"))
      {
         layer.section = static_cast<SectionType>(in.u32());
      }
      in.seek(dataStart + length);
   }
}

LayerRecord readLayerRecord(ByteReader& in)
{
   LayerRecord layer;
   layer.top = in.i32();
   layer.left = in.i32();
   layer.bottom = in.i32();
   layer.right = in.i32();
   const uint16_t channelCount = in.u16();
   for (uint16_t c = 0; (c < channelCount) && !in.hasFailed(); ++c)
   {
      ChannelInfo channel;
      channel.id = in.i16();
      channel.length = in.u32();
      layer.channels.push_back(channel);
   }
   in.skip(8);  // "8BIM" and the blend mode
   layer.opacity = in.u8();
   in.skip(1);  // clipping
   layer.isVisible = (in.u8() & hiddenFlag) == 0;
   in.skip(1);  // filler
   const uint32_t extraLength = in.u32();
   const size_t extraEnd = in.position() + extraLength;
   in.skip(in.u32());  // layer mask
   in.skip(in.u32());  // blending ranges
   const uint8_t nameLength = in.u8();
   layer.name = in.text(nameLength);
   const size_t paddedName = ((nameLength + 1 + layerNameAlignment - 1) / layerNameAlignment) * layerNameAlignment;
   in.skip(paddedName - nameLength - 1);
   readExtraBlocks(in, extraEnd, layer);
   in.seek(extraEnd);
   return layer;
}

// PackBits: a header byte n, then n + 1 literal bytes (n >= 0) or one byte repeated 1 - n
// times (n < 0, except -128, which does nothing).
bool unpackBitsRow(ByteReader& in, size_t packedLength, std::span<uint8_t> row)
{
   const size_t end = in.position() + packedLength;
   size_t x = 0;
   while ((in.position() < end) && !in.hasFailed())
   {
      const auto header = static_cast<int8_t>(in.u8());
      if (header >= 0)
      {
         for (int i = 0; i <= header; ++i)
         {
            const uint8_t value = in.u8();
            if (x < row.size())
            {
               row[x++] = value;
            }
         }
      }
      else if (header != -128)
      {
         const uint8_t value = in.u8();
         for (int i = 0; i < 1 - header; ++i)
         {
            if (x < row.size())
            {
               row[x++] = value;
            }
         }
      }
   }
   return !in.hasFailed();
}

std::optional<std::vector<uint8_t>> inflate(std::span<const uint8_t> compressed, size_t expectedSize)
{
   std::vector<uint8_t> out(expectedSize);
   const int written = stbi_zlib_decode_buffer(
      reinterpret_cast<char*>(out.data()),
      static_cast<int>(out.size()),
      reinterpret_cast<const char*>(compressed.data()),
      static_cast<int>(compressed.size())
   );
   if (written != static_cast<int>(expectedSize))
   {
      return std::nullopt;
   }
   return out;
}

// Undoes zip prediction: within a row, each sample was stored as the difference to the one before.
void addUpPredictedRows(std::vector<uint8_t>& samples, int width, int height, size_t bytesPerSample)
{
   for (int y = 0; y < height; ++y)
   {
      uint8_t* row = samples.data() + (static_cast<size_t>(y) * width * bytesPerSample);
      for (int x = 1; x < width; ++x)
      {
         if (bytesPerSample == 1)
         {
            row[x] = static_cast<uint8_t>(row[x] + row[x - 1]);
            continue;
         }
         uint8_t* sample = row + (static_cast<size_t>(x) * bytesPerSample);
         const auto previous = static_cast<uint16_t>((sample[-2] << 8) | sample[-1]);
         const auto value = static_cast<uint16_t>(((sample[0] << 8) | sample[1]) + previous);
         sample[0] = static_cast<uint8_t>(value >> 8);
         sample[1] = static_cast<uint8_t>(value);
      }
   }
}

// 16-bit samples (big-endian) to 8 bits, rounded.
std::vector<uint8_t> toEightBits(const std::vector<uint8_t>& samples, size_t bytesPerSample)
{
   if (bytesPerSample == 1)
   {
      return samples;
   }
   constexpr uint32_t sixteenToEight = 257;  // 65535 / 255
   std::vector<uint8_t> plane(samples.size() / bytesPerSample);
   for (size_t i = 0; i < plane.size(); ++i)
   {
      const uint32_t value = (static_cast<uint32_t>(samples[i * 2]) << 8) | samples[(i * 2) + 1];
      plane[i] = static_cast<uint8_t>((value + (sixteenToEight / 2)) / sixteenToEight);
   }
   return plane;
}

// One channel of a layer as 8-bit samples; `channelLength` counts the compression field too.
std::optional<std::vector<uint8_t>> readChannelPlane(ByteReader& in, int width, int height, size_t channelLength, const PixelFormat& format)
{
   const size_t bytesPerSample = format.bytesPerSample();
   const size_t rowBytes = static_cast<size_t>(width) * bytesPerSample;
   std::vector<uint8_t> samples(rowBytes * height);
   const uint16_t compression = in.u16();
   if (compression == rawCompression)
   {
      const auto raw = in.bytes(samples.size());
      std::ranges::copy(raw, samples.begin());
   }
   else if (compression == rleCompression)
   {
      std::vector<uint16_t> rowLengths(height);
      for (uint16_t& length : rowLengths)
      {
         length = in.u16();
      }
      for (int y = 0; y < height; ++y)
      {
         unpackBitsRow(in, rowLengths[y], std::span(samples).subspan(static_cast<size_t>(y) * rowBytes, rowBytes));
      }
   }
   else if ((compression == zipCompression) || (compression == zipPredictedCompression))
   {
      const auto inflated = inflate(in.bytes(channelLength - std::min(channelLength, compressionBytes)), samples.size());
      if (!inflated)
      {
         return std::nullopt;
      }
      samples = *inflated;
      if (compression == zipPredictedCompression)
      {
         addUpPredictedRows(samples, width, height, bytesPerSample);
      }
   }
   else
   {
      return std::nullopt;
   }
   if (in.hasFailed())
   {
      return std::nullopt;
   }
   return toEightBits(samples, bytesPerSample);
}

// The layer's pixels from its channels, whatever the colour mode. CMYK is converted without a
// colour profile: close to what Photoshop shows, not exact.
Image composeImage(int width, int height, const PixelFormat& format, const std::map<int16_t, std::vector<uint8_t>>& planes)
{
   Image image(width, height);
   auto sample = [&planes](int16_t channel, size_t i, uint8_t fallback)
   {
      const auto it = planes.find(channel);
      return (it != planes.end()) ? it->second[i] : fallback;
   };
   for (size_t i = 0; i < image.pixels.size(); ++i)
   {
      Rgba& p = image.pixels[i];
      p.a = sample(alphaChannel, i, maxByte);
      if (format.mode == grayscaleMode)
      {
         p.r = p.g = p.b = sample(0, i, 0);
      }
      else if (format.mode == cmykMode)
      {
         // Photoshop stores ink inverted: 255 is no ink.
         const int black = sample(3, i, maxByte);
         p.r = static_cast<uint8_t>((sample(0, i, maxByte) * black + (maxByte / 2)) / maxByte);
         p.g = static_cast<uint8_t>((sample(1, i, maxByte) * black + (maxByte / 2)) / maxByte);
         p.b = static_cast<uint8_t>((sample(2, i, maxByte) * black + (maxByte / 2)) / maxByte);
      }
      else
      {
         p.r = sample(0, i, 0);
         p.g = sample(1, i, 0);
         p.b = sample(2, i, 0);
      }
   }
   return image;
}

std::optional<std::string> readChannelData(ByteReader& in, LayerRecord& layer, const PixelFormat& format)
{
   const bool hasPixels = (layer.width() > 0) && (layer.height() > 0) && (layer.section == SectionType::Layer);
   std::map<int16_t, std::vector<uint8_t>> planes;
   for (const ChannelInfo& channel : layer.channels)
   {
      const size_t start = in.position();
      const bool isWanted = (channel.id == alphaChannel) || ((channel.id >= 0) && (channel.id < format.colorChannels()));
      if (hasPixels && isWanted)
      {
         auto plane = readChannelPlane(in, layer.width(), layer.height(), channel.length, format);
         if (!plane)
         {
            return "Layer \"" + layer.name + "\" uses a compression Kinetik cannot read";
         }
         planes[channel.id] = std::move(*plane);
      }
      in.seek(start + channel.length);
      if (in.hasFailed())
      {
         return "The file ends inside layer \"" + layer.name + "\"";
      }
   }
   if (hasPixels)
   {
      layer.image = composeImage(layer.width(), layer.height(), format, planes);
   }
   return std::nullopt;
}

struct OpenGroup
{
   std::string name;
   bool isVisible = true;
};

// Walks the records top to bottom, so each group opens before its layers.
LayerStack stackOf(std::vector<LayerRecord>& records, int width, int height)
{
   LayerStack stack;
   stack.width = width;
   stack.height = height;
   std::vector<OpenGroup> groups;
   for (auto record = records.rbegin(); record != records.rend(); ++record)
   {
      switch (record->section)
      {
         case SectionType::OpenFolder:
         case SectionType::ClosedFolder:
            groups.push_back({record->name, record->isVisible});
            continue;
         case SectionType::GroupEnd:
            if (!groups.empty())
            {
               groups.pop_back();
            }
            continue;
         case SectionType::Layer:
            break;
      }
      const bool isShown = record->isVisible && std::ranges::all_of(groups, &OpenGroup::isVisible);
      if (!isShown || record->image.isEmpty())
      {
         continue;
      }
      StackedLayer layer;
      layer.name = record->name;
      for (const OpenGroup& g : groups)
      {
         layer.groups.push_back(g.name);
      }
      layer.image = std::move(record->image);
      applyOpacity(layer.image, record->opacity);
      layer.left = record->left;
      layer.top = record->top;
      stack.layers.push_back(std::move(layer));
   }
   std::ranges::reverse(stack.layers);
   return stack;
}

// The layer records and their pixels, from the layer count on.
std::expected<std::vector<LayerRecord>, std::string> readLayers(ByteReader& in, const PixelFormat& format)
{
   const int layerCount = std::abs(in.i16());  // negative: the first alpha channel is the merged image's
   std::vector<LayerRecord> records;
   for (int i = 0; (i < layerCount) && !in.hasFailed(); ++i)
   {
      records.push_back(readLayerRecord(in));
   }
   for (LayerRecord& record : records)
   {
      if (const auto error = readChannelData(in, record, format))
      {
         return std::unexpected(*error);
      }
   }
   return records;
}

// Finds the extra block of 16-bit layers after the global layer mask; true when found.
bool seekSixteenBitLayers(ByteReader& in, size_t sectionEnd)
{
   in.skip(in.u32());  // global layer mask
   while ((in.position() + extraBlockHeaderBytes) <= sectionEnd)
   {
      in.skip(4);  // "8BIM" or "8B64"
      const std::string key = in.text(4);
      const uint32_t length = in.u32();
      if (key == sixteenBitLayersKey)
      {
         return !in.hasFailed();
      }
      in.skip(length);
      if (in.hasFailed())
      {
         return false;
      }
   }
   return false;
}

std::optional<std::string> checkFormat(const PixelFormat& format)
{
   const bool isKnownMode = (format.mode == rgbMode) || (format.mode == cmykMode) || (format.mode == grayscaleMode);
   if (!isKnownMode)
   {
      return "Only RGB, CMYK and greyscale Photoshop files can be imported (Image > Mode > RGB Color)";
   }
   if ((format.depth != 8) && (format.depth != 16))
   {
      return "Only 8-bit and 16-bit Photoshop files can be imported (Image > Mode > 16 Bits/Channel)";
   }
   return std::nullopt;
}
}  // namespace

std::expected<LayerStack, std::string> readPsd(std::span<const uint8_t> bytes)
{
   ByteReader in(bytes, ByteReader::Order::BigEndian);
   if (in.text(4) != "8BPS")
   {
      return std::unexpected("Not a Photoshop file");
   }
   if (in.u16() != supportedVersion)
   {
      return std::unexpected("Large Photoshop documents (PSB) are not supported; save as PSD");
   }
   in.skip(headerReservedBytes);
   in.u16();  // channels of the merged image
   const auto height = static_cast<int>(in.u32());
   const auto width = static_cast<int>(in.u32());
   PixelFormat format;
   format.depth = in.u16();
   format.mode = in.u16();
   if (const auto error = checkFormat(format))
   {
      return std::unexpected(*error);
   }
   in.skip(in.u32());  // colour mode data
   in.skip(in.u32());  // image resources
   const uint32_t sectionLength = in.u32();
   const size_t sectionEnd = in.position() + sectionLength;
   const uint32_t layerInfoLength = in.u32();
   const bool hasLayers = (layerInfoLength != 0) || ((format.depth == 16) && seekSixteenBitLayers(in, sectionEnd));
   if (!hasLayers || in.hasFailed())
   {
      return std::unexpected("The Photoshop file has no layers");
   }
   auto records = readLayers(in, format);
   if (!records)
   {
      return std::unexpected(records.error());
   }
   if (in.hasFailed())
   {
      return std::unexpected("The Photoshop file is damaged or cut short");
   }
   return stackOf(*records, width, height);
}
