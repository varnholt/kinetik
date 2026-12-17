#include "io/psd_reader.h"

#include <algorithm>
#include <cstdlib>
#include <optional>

#include "io/byte_reader.h"

namespace
{
constexpr uint16_t supportedVersion = 1;  // 2 is the large document format (PSB)
constexpr uint16_t supportedDepth = 8;
constexpr uint16_t rgbMode = 3;
constexpr size_t headerReservedBytes = 6;
constexpr uint8_t hiddenFlag = 0x02;
constexpr size_t layerNameAlignment = 4;
constexpr size_t extraBlockHeaderBytes = 12;  // signature, key, length
constexpr uint16_t rawCompression = 0;
constexpr uint16_t rleCompression = 1;

// Channel ids in a layer record; masks (-2, -3) are skipped.
constexpr int16_t redChannel = 0;
constexpr int16_t greenChannel = 1;
constexpr int16_t blueChannel = 2;
constexpr int16_t alphaChannel = -1;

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

std::optional<std::vector<uint8_t>> readChannelPlane(ByteReader& in, int width, int height)
{
   std::vector<uint8_t> plane(static_cast<size_t>(width) * height);
   const uint16_t compression = in.u16();
   if (compression == rawCompression)
   {
      const auto raw = in.bytes(plane.size());
      std::ranges::copy(raw, plane.begin());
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
         unpackBitsRow(in, rowLengths[y], std::span(plane).subspan(static_cast<size_t>(y) * width, width));
      }
   }
   else
   {
      return std::nullopt;  // zip compression: Photoshop writes it only for 16 and 32 bit files
   }
   if (in.hasFailed())
   {
      return std::nullopt;
   }
   return plane;
}

void storeChannel(Image& image, int16_t id, const std::vector<uint8_t>& plane)
{
   for (size_t i = 0; i < plane.size(); ++i)
   {
      Rgba& p = image.pixels[i];
      switch (id)
      {
         case redChannel:
            p.r = plane[i];
            break;
         case greenChannel:
            p.g = plane[i];
            break;
         case blueChannel:
            p.b = plane[i];
            break;
         case alphaChannel:
            p.a = plane[i];
            break;
         default:
            break;
      }
   }
}

bool isColorOrAlpha(int16_t id)
{
   return (id == redChannel) || (id == greenChannel) || (id == blueChannel) || (id == alphaChannel);
}

std::optional<std::string> readChannelData(ByteReader& in, LayerRecord& layer)
{
   const bool hasPixels = (layer.width() > 0) && (layer.height() > 0) && (layer.section == SectionType::Layer);
   const bool hasAlpha = std::ranges::any_of(layer.channels, [](const ChannelInfo& c) { return c.id == alphaChannel; });
   if (hasPixels)
   {
      constexpr uint8_t opaqueAlpha = 255;
      layer.image = Image(layer.width(), layer.height());
      layer.image.clear({0, 0, 0, hasAlpha ? uint8_t{0} : opaqueAlpha});
   }
   for (const ChannelInfo& channel : layer.channels)
   {
      const size_t start = in.position();
      if (hasPixels && isColorOrAlpha(channel.id))
      {
         const auto plane = readChannelPlane(in, layer.width(), layer.height());
         if (!plane)
         {
            return "Layer \"" + layer.name + "\" uses a compression Kinetik cannot read";
         }
         storeChannel(layer.image, channel.id, *plane);
      }
      in.seek(start + channel.length);
      if (in.hasFailed())
      {
         return "The file ends inside layer \"" + layer.name + "\"";
      }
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
   const uint16_t depth = in.u16();
   const uint16_t mode = in.u16();
   if ((depth != supportedDepth) || (mode != rgbMode))
   {
      return std::unexpected("Only 8-bit RGB Photoshop files can be imported (Image > Mode > RGB, 8 bits)");
   }
   in.skip(in.u32());  // colour mode data
   in.skip(in.u32());  // image resources
   in.u32();           // length of the layer and mask section
   const uint32_t layerInfoLength = in.u32();
   if ((layerInfoLength == 0) || in.hasFailed())
   {
      return std::unexpected("The Photoshop file has no layers");
   }
   const int layerCount = std::abs(in.i16());  // negative: the first alpha channel is the merged image's
   std::vector<LayerRecord> records;
   for (int i = 0; (i < layerCount) && !in.hasFailed(); ++i)
   {
      records.push_back(readLayerRecord(in));
   }
   for (LayerRecord& record : records)
   {
      if (const auto error = readChannelData(in, record))
      {
         return std::unexpected(*error);
      }
   }
   if (in.hasFailed())
   {
      return std::unexpected("The Photoshop file is damaged or cut short");
   }
   return stackOf(records, width, height);
}
