#include "layered_fixtures.h"

#include <algorithm>
#include <fstream>

namespace
{
constexpr uint8_t psdHiddenFlag = 0x02;

class ByteWriter
{
public:
   explicit ByteWriter(bool isBigEndian) : _isBigEndian(isBigEndian)
   {
   }

   void number(uint32_t value, int bytes)
   {
      for (int i = 0; i < bytes; ++i)
      {
         const int shift = 8 * (_isBigEndian ? (bytes - 1 - i) : i);
         _bytes.push_back(static_cast<uint8_t>(value >> shift));
      }
   }

   void u8(uint32_t v)
   {
      number(v, 1);
   }

   void u16(uint32_t v)
   {
      number(v, 2);
   }

   void u32(uint32_t v)
   {
      number(v, 4);
   }

   void text(const std::string& s)
   {
      _bytes.insert(_bytes.end(), s.begin(), s.end());
   }

   void append(const std::vector<uint8_t>& b)
   {
      _bytes.insert(_bytes.end(), b.begin(), b.end());
   }

   // Writes the length of everything appended by `fill`, in front of it.
   template <typename Fill>
   void sized(int lengthBytes, Fill&& fill, int extraLength = 0)
   {
      ByteWriter inner(_isBigEndian);
      fill(inner);
      number(static_cast<uint32_t>(inner._bytes.size()) + extraLength, lengthBytes);
      append(inner._bytes);
   }

   const std::vector<uint8_t>& bytes() const
   {
      return _bytes;
   }

   size_t size() const
   {
      return _bytes.size();
   }

private:
   bool _isBigEndian;
   std::vector<uint8_t> _bytes;
};

// --- Photoshop ---------------------------------------------------------------------------

// A zlib stream of uncompressed ("stored") deflate blocks: valid zlib without a compressor.
std::vector<uint8_t> zlibStored(const std::vector<uint8_t>& data)
{
   constexpr size_t maxBlock = 65535;
   constexpr uint32_t adlerModulus = 65521;
   std::vector<uint8_t> out{0x78, 0x01};
   size_t offset = 0;
   do
   {
      const size_t count = std::min(maxBlock, data.size() - offset);
      const bool isLast = (offset + count) == data.size();
      out.push_back(isLast ? 1 : 0);
      out.push_back(static_cast<uint8_t>(count));
      out.push_back(static_cast<uint8_t>(count >> 8));
      out.push_back(static_cast<uint8_t>(~count));
      out.push_back(static_cast<uint8_t>(~count >> 8));
      out.insert(out.end(), data.begin() + offset, data.begin() + offset + count);
      offset += count;
   } while (offset < data.size());
   uint32_t a = 1;
   uint32_t b = 0;
   for (uint8_t byte : data)
   {
      a = (a + byte) % adlerModulus;
      b = (b + a) % adlerModulus;
   }
   const uint32_t adler = (b << 16) | a;
   for (int shift = 24; shift >= 0; shift -= 8)
   {
      out.push_back(static_cast<uint8_t>(adler >> shift));
   }
   return out;
}

struct PsdRecord
{
   std::string name;
   const Image* image = nullptr;
   int left = 0;
   int top = 0;
   bool isVisible = true;
   uint8_t opacity = 255;
   bool isCompressed = false;
   int section = 0;  // 0 layer, 1 open folder, 3 group end
};

// The channel ids a layer has in each mode, and the 8-bit value of each from a pixel. CMYK is
// written without black ink, inverted as Photoshop stores it: cyan 255 - (255 - red) = red.
std::vector<int> channelIds(const PhotoshopFormat& format)
{
   switch (format.mode)
   {
      case PhotoshopFormat::Mode::Cmyk:
         return {0, 1, 2, 3, -1};
      case PhotoshopFormat::Mode::Grayscale:
         return {0, -1};
      default:
         return {0, 1, 2, -1};
   }
}

uint8_t channelValue(const Rgba& p, int id)
{
   switch (id)
   {
      case 0:
         return p.r;
      case 1:
         return p.g;
      case 2:
         return p.b;
      case 3:
         return 255;  // black, inverted: no ink
      default:
         return p.a;
   }
}

// The channel's samples, big-endian, as wide as the format's depth.
std::vector<uint8_t> channelPlane(const Image& image, int id, const PhotoshopFormat& format)
{
   std::vector<uint8_t> plane;
   for (const Rgba& p : image.pixels)
   {
      const uint8_t value = channelValue(p, id);
      if (format.depth == 16)
      {
         const uint32_t wide = value * 257u;
         plane.push_back(static_cast<uint8_t>(wide >> 8));
         plane.push_back(static_cast<uint8_t>(wide));
      }
      else
      {
         plane.push_back(value);
      }
   }
   return plane;
}

// Zip prediction: each sample of a row stored as the difference to the one before.
std::vector<uint8_t> predicted(std::vector<uint8_t> plane, int width, const PhotoshopFormat& format)
{
   const size_t bytes = static_cast<size_t>(format.depth / 8);
   const size_t rowBytes = static_cast<size_t>(width) * bytes;
   for (size_t row = 0; row < plane.size(); row += rowBytes)
   {
      for (size_t x = static_cast<size_t>(width) - 1; x > 0; --x)
      {
         uint8_t* sample = plane.data() + row + (x * bytes);
         if (bytes == 1)
         {
            sample[0] = static_cast<uint8_t>(sample[0] - sample[-1]);
            continue;
         }
         const auto value = static_cast<uint16_t>(((sample[0] << 8) | sample[1]) - ((sample[-2] << 8) | sample[-1]));
         sample[0] = static_cast<uint8_t>(value >> 8);
         sample[1] = static_cast<uint8_t>(value);
      }
   }
   return plane;
}

// PackBits with literal runs only: valid, and enough to exercise the decoder.
std::vector<uint8_t> packRow(const uint8_t* row, int width)
{
   constexpr int maxLiteral = 128;
   std::vector<uint8_t> packed;
   for (int x = 0; x < width; x += maxLiteral)
   {
      const int count = std::min(maxLiteral, width - x);
      packed.push_back(static_cast<uint8_t>(count - 1));
      packed.insert(packed.end(), row + x, row + x + count);
   }
   return packed;
}

std::vector<uint8_t> channelData(const PsdRecord& record, int id, const PhotoshopFormat& format)
{
   ByteWriter out(true);
   if (record.image == nullptr)
   {
      out.u16(0);
      return out.bytes();
   }
   const std::vector<uint8_t> plane = channelPlane(*record.image, id, format);
   const int width = record.image->width * (format.depth / 8);
   if (format.isZipped)
   {
      out.u16(format.isPredicted ? 3 : 2);
      out.append(zlibStored(format.isPredicted ? predicted(plane, record.image->width, format) : plane));
      return out.bytes();
   }
   if (!record.isCompressed)
   {
      out.u16(0);
      out.append(plane);
      return out.bytes();
   }
   out.u16(1);
   std::vector<std::vector<uint8_t>> rows;
   for (int y = 0; y < record.image->height; ++y)
   {
      rows.push_back(packRow(plane.data() + static_cast<size_t>(y) * width, width));
      out.u16(static_cast<uint32_t>(rows.back().size()));
   }
   for (const auto& row : rows)
   {
      out.append(row);
   }
   return out.bytes();
}

void writeRecord(ByteWriter& out, const PsdRecord& r, const std::vector<int>& ids, const std::vector<std::vector<uint8_t>>& channels)
{
   const int width = (r.image != nullptr) ? r.image->width : 0;
   const int height = (r.image != nullptr) ? r.image->height : 0;
   out.u32(r.top);
   out.u32(r.left);
   out.u32(r.top + height);
   out.u32(r.left + width);
   out.u16(static_cast<uint32_t>(ids.size()));
   for (size_t c = 0; c < ids.size(); ++c)
   {
      out.u16(static_cast<uint16_t>(ids[c]));
      out.u32(static_cast<uint32_t>(channels[c].size()));
   }
   out.text("8BIMnorm");
   out.u8(r.opacity);
   out.u8(0);
   out.u8(r.isVisible ? 0 : psdHiddenFlag);
   out.u8(0);
   out.sized(
      4,
      [&r](ByteWriter& extra)
      {
         extra.u32(0);  // no mask
         extra.u32(0);  // no blending ranges
         const std::string shortName = r.name.substr(0, 31);
         extra.u8(static_cast<uint32_t>(shortName.size()));
         extra.text(shortName);
         for (size_t padded = shortName.size() + 1; padded % 4 != 0; ++padded)
         {
            extra.u8(0);
         }
         extra.text("8BIMluni");
         extra.sized(
            4,
            [&r](ByteWriter& unicode)
            {
               unicode.u32(static_cast<uint32_t>(r.name.size()));
               for (char c : r.name)
               {
                  unicode.u16(static_cast<uint8_t>(c));
               }
            }
         );
         if (r.section != 0)
         {
            extra.text("8BIMlsct");
            extra.u32(4);
            extra.u32(r.section);
         }
      }
   );
}
}  // namespace

std::vector<uint8_t> photoshopFile(
   int width,
   int height,
   const std::vector<FixtureLayer>& layers,
   const std::vector<FixtureGroup>& groups,
   const PhotoshopFormat& format
)
{
   std::vector<PsdRecord> records;
   for (size_t i = 0; i < layers.size(); ++i)
   {
      for (const FixtureGroup& g : groups)
      {
         if (g.first == i)
         {
            records.push_back({.name = "</Layer group>", .section = 3});
         }
      }
      const FixtureLayer& l = layers[i];
      records.push_back({l.name, &l.image, l.left, l.top, l.isVisible, l.opacity, l.isCompressed, 0});
      for (const FixtureGroup& g : groups)
      {
         if (g.last == i)
         {
            records.push_back({.name = g.name, .isVisible = g.isVisible, .section = 1});
         }
      }
   }

   ByteWriter out(true);
   out.text("8BPS");
   out.u16(1);
   out.append(std::vector<uint8_t>(6, 0));
   const std::vector<int> ids = channelIds(format);
   const uint32_t modes[] = {3, 4, 1};
   out.u16(static_cast<uint32_t>(ids.size()));
   out.u32(height);
   out.u32(width);
   out.u16(format.depth);
   out.u16(modes[static_cast<int>(format.mode)]);
   out.u32(0);  // colour mode data
   out.u32(0);  // image resources
   auto layerInfo = [&records, &ids, &format](ByteWriter& info)
   {
      info.u16(static_cast<uint32_t>(records.size()));
      std::vector<std::vector<std::vector<uint8_t>>> data;
      for (const PsdRecord& r : records)
      {
         data.emplace_back();
         for (int id : ids)
         {
            data.back().push_back(channelData(r, id, format));
         }
         writeRecord(info, r, ids, data.back());
      }
      for (const auto& channels : data)
      {
         for (const auto& channel : channels)
         {
            info.append(channel);
         }
      }
   };
   out.sized(
      4,
      [&layerInfo, &format](ByteWriter& section)
      {
         if (format.depth == 16)
         {
            section.u32(0);  // no 8-bit layer info: the layers follow in "Lr16"
            section.u32(0);  // global layer mask
            section.text("8BIMLr16");
            section.sized(4, layerInfo);
            return;
         }
         section.sized(4, layerInfo);
         section.u32(0);  // global layer mask
      }
   );
   // The merged image, raw and blank: Kinetik reads the layers.
   out.u16(0);
   out.append(std::vector<uint8_t>(static_cast<size_t>(width) * height * ids.size() * (format.depth / 8), 0));
   return out.bytes();
}

// --- Aseprite ----------------------------------------------------------------------------

namespace
{
constexpr uint16_t celChunk = 0x2005;

using Chunks = std::vector<std::vector<uint8_t>>;

template <typename Fill>
void addChunk(Chunks& chunks, uint16_t type, Fill&& fill)
{
   ByteWriter c(false);
   c.sized(
      4,
      [&](ByteWriter& body)
      {
         body.u16(type);
         fill(body);
      },
      4
   );
   chunks.push_back(c.bytes());
}

void writeCel(ByteWriter& b, size_t layer, const Image& image, int left, int top, bool isCompressed)
{
   b.u16(static_cast<uint32_t>(layer));
   b.u16(static_cast<uint16_t>(left));
   b.u16(static_cast<uint16_t>(top));
   b.u8(255);
   b.u16(isCompressed ? 2 : 0);
   b.u16(0);
   b.append(std::vector<uint8_t>(5, 0));
   b.u16(image.width);
   b.u16(image.height);
   const auto* pixels = reinterpret_cast<const uint8_t*>(image.pixels.data());
   const std::vector<uint8_t> bytes(pixels, pixels + (image.pixels.size() * sizeof(Rgba)));
   b.append(isCompressed ? zlibStored(bytes) : bytes);
}

void writeLinkedCel(ByteWriter& b, size_t layer, int linkedFrame)
{
   b.u16(static_cast<uint32_t>(layer));
   b.u16(0);
   b.u16(0);
   b.u8(255);
   b.u16(1);
   b.u16(0);
   b.append(std::vector<uint8_t>(5, 0));
   b.u16(linkedFrame);
}

std::vector<uint8_t> frameOf(const Chunks& chunks)
{
   size_t chunkBytes = 0;
   for (const auto& c : chunks)
   {
      chunkBytes += c.size();
   }
   constexpr uint32_t frameHeaderBytes = 16;
   ByteWriter frame(false);
   frame.u32(frameHeaderBytes + static_cast<uint32_t>(chunkBytes));
   frame.u16(0xF1FA);
   frame.u16(static_cast<uint32_t>(chunks.size()));
   frame.u16(100);
   frame.u16(0);
   frame.u32(static_cast<uint32_t>(chunks.size()));
   for (const auto& c : chunks)
   {
      frame.append(c);
   }
   return frame.bytes();
}
}  // namespace

std::vector<uint8_t> asepriteFile(int width, int height, const std::vector<FixtureLayer>& layers, const std::vector<FixtureCel>& laterCels)
{
   constexpr uint16_t layerChunk = 0x2004;
   Chunks chunks;
   auto chunk = [&chunks](uint16_t type, auto&& fill) { addChunk(chunks, type, fill); };
   for (const FixtureLayer& l : layers)
   {
      chunk(
         layerChunk,
         [&l](ByteWriter& b)
         {
            b.u16(l.isVisible ? 1 : 0);
            b.u16(l.isGroup ? 1 : 0);
            b.u16(l.groupLevel);
            b.u32(0);
            b.u16(0);
            b.u8(l.opacity);
            b.append({0, 0, 0});
            b.u16(static_cast<uint32_t>(l.name.size()));
            b.text(l.name);
         }
      );
   }
   for (size_t i = 0; i < layers.size(); ++i)
   {
      const FixtureLayer& l = layers[i];
      if (l.isGroup)
      {
         continue;
      }
      chunk(celChunk, [&l, i](ByteWriter& b) { writeCel(b, i, l.image, l.left, l.top, l.isCompressed); });
   }
   std::vector<Chunks> frames{chunks};
   for (const FixtureCel& cel : laterCels)
   {
      if (frames.size() <= static_cast<size_t>(cel.frame))
      {
         frames.resize(cel.frame + 1);
      }
      addChunk(
         frames[cel.frame],
         celChunk,
         [&cel](ByteWriter& b)
         {
            if (cel.isLinked)
            {
               writeLinkedCel(b, cel.layer, 0);
               return;
            }
            writeCel(b, cel.layer, cel.image, cel.left, cel.top, true);
         }
      );
   }
   ByteWriter frameBytes(false);
   for (const Chunks& frame : frames)
   {
      frameBytes.append(frameOf(frame));
   }

   constexpr size_t headerBytes = 128;
   ByteWriter out(false);
   out.u32(static_cast<uint32_t>(headerBytes + frameBytes.size()));
   out.u16(0xA5E0);
   out.u16(static_cast<uint32_t>(frames.size()));
   out.u16(width);
   out.u16(height);
   out.u16(32);
   out.u32(1);  // layer opacity is valid
   out.u16(100);
   out.u32(0);
   out.u32(0);
   out.u8(0);
   out.append(std::vector<uint8_t>(headerBytes - out.size(), 0));
   out.append(frameBytes.bytes());
   return out.bytes();
}

void writeFile(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
   std::filesystem::create_directories(path.parent_path());
   std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
