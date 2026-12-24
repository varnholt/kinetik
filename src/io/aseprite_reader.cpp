#include "io/aseprite_reader.h"

#include <algorithm>
#include <array>
#include <optional>

#include <stb_image.h>

#include "io/byte_reader.h"

namespace
{
constexpr uint16_t fileMagic = 0xA5E0;
constexpr uint16_t frameMagic = 0xF1FA;
constexpr size_t headerBytes = 128;
constexpr size_t frameHeaderBytes = 16;
constexpr size_t chunkHeaderBytes = 6;
constexpr uint32_t layerOpacityIsValid = 1;  // header flag

constexpr uint16_t oldPaletteChunk = 0x0004;
constexpr uint16_t layerChunk = 0x2004;
constexpr uint16_t celChunk = 0x2005;
constexpr uint16_t paletteChunk = 0x2019;

constexpr uint16_t visibleFlag = 1;
constexpr uint16_t backgroundFlag = 8;
constexpr uint16_t paletteEntryHasName = 1;

constexpr uint16_t rgbaDepth = 32;
constexpr uint16_t grayscaleDepth = 16;
constexpr uint16_t indexedDepth = 8;
constexpr size_t paletteSize = 256;
constexpr uint8_t opaque = 255;

enum class LayerType : uint16_t
{
   Image = 0,
   Group = 1,
   Tilemap = 2
};

enum class CelType : uint16_t
{
   Raw = 0,
   Linked = 1,
   Compressed = 2,
   CompressedTilemap = 3
};

struct FileHeader
{
   int width = 0;
   int height = 0;
   int frames = 1;
   uint16_t depth = rgbaDepth;
   bool isLayerOpacityValid = false;
   uint8_t transparentIndex = 0;
};

struct AsepriteLayer
{
   std::string name;
   bool isVisible = true;
   bool isBackground = false;
   LayerType type = LayerType::Image;
   int childLevel = 0;
   uint8_t opacity = opaque;
};

struct Cel
{
   Image image;
   int left = 0;
   int top = 0;
   uint8_t opacity = opaque;
};

struct Sprite
{
   FileHeader header;
   std::array<Rgba, paletteSize> palette{};
   bool hasNewPalette = false;
   std::vector<AsepriteLayer> layers;
   std::vector<std::vector<std::optional<Cel>>> frames;  // by frame, then by layer
};

std::string readString(ByteReader& in)
{
   return in.text(in.u16());
}

FileHeader readFileHeader(ByteReader& in)
{
   FileHeader header;
   in.u32();  // file size
   in.u16();  // magic, checked by the caller
   header.frames = in.u16();
   header.width = in.u16();
   header.height = in.u16();
   header.depth = in.u16();
   header.isLayerOpacityValid = (in.u32() & layerOpacityIsValid) != 0;
   in.skip(2 + 4 + 4);  // speed and two reserved words
   header.transparentIndex = in.u8();
   in.seek(headerBytes);
   return header;
}

void readLayer(ByteReader& in, Sprite& sprite)
{
   AsepriteLayer layer;
   const uint16_t flags = in.u16();
   layer.isVisible = (flags & visibleFlag) != 0;
   layer.isBackground = (flags & backgroundFlag) != 0;
   layer.type = static_cast<LayerType>(in.u16());
   layer.childLevel = in.u16();
   in.skip(4);  // default width and height
   in.u16();    // blend mode
   const uint8_t opacity = in.u8();
   layer.opacity = sprite.header.isLayerOpacityValid ? opacity : opaque;
   in.skip(3);
   layer.name = readString(in);
   sprite.layers.push_back(layer);
}

void readPalette(ByteReader& in, Sprite& sprite)
{
   in.u32();  // new palette size
   const uint32_t first = in.u32();
   const uint32_t last = in.u32();
   in.skip(8);
   for (uint32_t i = first; (i <= last) && !in.hasFailed(); ++i)
   {
      const uint16_t flags = in.u16();
      const Rgba color{in.u8(), in.u8(), in.u8(), in.u8()};
      if (i < paletteSize)
      {
         sprite.palette[i] = color;
      }
      if ((flags & paletteEntryHasName) != 0)
      {
         readString(in);
      }
   }
   sprite.hasNewPalette = true;
}

// Files from before Aseprite 1.2 only have this one; newer files have both.
void readOldPalette(ByteReader& in, Sprite& sprite)
{
   if (sprite.hasNewPalette)
   {
      return;
   }
   const uint16_t packets = in.u16();
   size_t index = 0;
   for (uint16_t p = 0; (p < packets) && !in.hasFailed(); ++p)
   {
      index += in.u8();
      const uint8_t count = in.u8();
      const size_t colors = (count == 0) ? paletteSize : count;
      for (size_t c = 0; c < colors; ++c)
      {
         const Rgba color{in.u8(), in.u8(), in.u8(), opaque};
         if (index < paletteSize)
         {
            sprite.palette[index] = color;
         }
         ++index;
      }
   }
}

size_t bytesPerPixel(uint16_t depth)
{
   switch (depth)
   {
      case rgbaDepth:
         return 4;
      case grayscaleDepth:
         return 2;
      default:
         return 1;
   }
}

Image decodePixels(std::span<const uint8_t> data, int width, int height, const Sprite& sprite, bool isBackground)
{
   Image image(width, height);
   const size_t stride = bytesPerPixel(sprite.header.depth);
   for (size_t i = 0; i < image.pixels.size(); ++i)
   {
      const uint8_t* p = data.data() + i * stride;
      switch (sprite.header.depth)
      {
         case rgbaDepth:
            image.pixels[i] = {p[0], p[1], p[2], p[3]};
            break;
         case grayscaleDepth:
            image.pixels[i] = {p[0], p[0], p[0], p[1]};
            break;
         default:
         {
            const bool isTransparent = !isBackground && (p[0] == sprite.header.transparentIndex);
            image.pixels[i] = isTransparent ? Rgba{} : sprite.palette[p[0]];
            break;
         }
      }
   }
   return image;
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

std::optional<Cel>& celAt(Sprite& sprite, size_t frame, size_t layer)
{
   std::vector<std::optional<Cel>>& cels = sprite.frames[frame];
   if (cels.size() <= layer)
   {
      cels.resize(layer + 1);
   }
   return cels[layer];
}

std::optional<std::string> readCel(ByteReader& in, size_t chunkEnd, Sprite& sprite, size_t frame)
{
   const uint16_t layerIndex = in.u16();
   Cel cel;
   cel.left = in.i16();
   cel.top = in.i16();
   cel.opacity = in.u8();
   const auto type = static_cast<CelType>(in.u16());
   in.skip(2 + 5);  // z-index and reserved
   if (layerIndex >= sprite.layers.size())
   {
      return std::nullopt;
   }
   if (type == CelType::Linked)
   {
      // The same cel as an earlier frame, which Aseprite stores only once.
      const uint16_t linkedFrame = in.u16();
      if (linkedFrame < frame)
      {
         celAt(sprite, frame, layerIndex) = celAt(sprite, linkedFrame, layerIndex);
      }
      return std::nullopt;
   }
   const bool isImage = (type == CelType::Raw) || (type == CelType::Compressed);
   if (!isImage)
   {
      return std::nullopt;
   }
   const int width = in.u16();
   const int height = in.u16();
   const size_t size = static_cast<size_t>(width) * height * bytesPerPixel(sprite.header.depth);
   std::vector<uint8_t> pixels;
   if (type == CelType::Raw)
   {
      const auto raw = in.bytes(size);
      pixels.assign(raw.begin(), raw.end());
   }
   else
   {
      const auto inflated = inflate(in.bytes(chunkEnd - std::min(chunkEnd, in.position())), size);
      if (!inflated)
      {
         return "The cel of layer \"" + sprite.layers[layerIndex].name + "\" cannot be unpacked";
      }
      pixels = *inflated;
   }
   if (in.hasFailed() || (pixels.size() != size))
   {
      return "The file ends inside layer \"" + sprite.layers[layerIndex].name + "\"";
   }
   cel.image = decodePixels(pixels, width, height, sprite, sprite.layers[layerIndex].isBackground);
   celAt(sprite, frame, layerIndex) = std::move(cel);
   return std::nullopt;
}

std::optional<std::string> readFrame(ByteReader& in, Sprite& sprite, size_t frame)
{
   const size_t frameStart = in.position();
   const uint32_t frameBytes = in.u32();
   if (in.u16() != frameMagic)
   {
      return "The Aseprite file is damaged (frame " + std::to_string(frame + 1) + " is missing)";
   }
   sprite.frames.emplace_back();
   const uint16_t oldChunkCount = in.u16();
   in.skip(4);  // duration and reserved
   const uint32_t newChunkCount = in.u32();
   const uint32_t chunkCount = (newChunkCount != 0) ? newChunkCount : oldChunkCount;
   in.seek(frameStart + frameHeaderBytes);
   for (uint32_t c = 0; (c < chunkCount) && !in.hasFailed(); ++c)
   {
      const size_t chunkStart = in.position();
      const uint32_t chunkSize = in.u32();
      const uint16_t type = in.u16();
      const size_t chunkEnd = chunkStart + std::max<size_t>(chunkSize, chunkHeaderBytes);
      if ((chunkEnd > frameStart + frameBytes) || (chunkEnd > in.size()))
      {
         return "The Aseprite file is damaged or cut short";
      }
      switch (type)
      {
         case layerChunk:
            readLayer(in, sprite);
            break;
         case celChunk:
            if (const auto error = readCel(in, chunkEnd, sprite, frame))
            {
               return error;
            }
            break;
         case paletteChunk:
            readPalette(in, sprite);
            break;
         case oldPaletteChunk:
            readOldPalette(in, sprite);
            break;
         default:
            break;
      }
      in.seek(chunkEnd);
   }
   in.seek(frameStart + frameBytes);
   return std::nullopt;
}

// The visible layers of one frame. Layers come bottom to top; a group is followed by its
// layers, one child level deeper.
std::vector<StackedLayer> layersOf(const Sprite& sprite, size_t frame)
{
   std::vector<StackedLayer> stacked;
   const std::vector<std::optional<Cel>>& cels = sprite.frames[frame];
   std::vector<const AsepriteLayer*> groups;
   for (size_t i = 0; i < sprite.layers.size(); ++i)
   {
      const AsepriteLayer& layer = sprite.layers[i];
      groups.resize(std::min(groups.size(), static_cast<size_t>(layer.childLevel)));
      if (layer.type == LayerType::Group)
      {
         groups.push_back(&layer);
         continue;
      }
      const bool isShown = layer.isVisible && std::ranges::all_of(groups, [](const AsepriteLayer* g) { return g->isVisible; });
      if (!isShown || (layer.type != LayerType::Image) || (i >= cels.size()) || !cels[i])
      {
         continue;
      }
      const Cel& cel = *cels[i];
      StackedLayer drawn;
      drawn.name = layer.name;
      for (const AsepriteLayer* g : groups)
      {
         drawn.groups.push_back(g->name);
      }
      drawn.image = cel.image;
      applyOpacity(drawn.image, (cel.opacity * layer.opacity + opaque / 2) / opaque);
      drawn.left = cel.left;
      drawn.top = cel.top;
      stacked.push_back(std::move(drawn));
   }
   return stacked;
}

LayerStack stackOf(const Sprite& sprite)
{
   LayerStack stack;
   stack.width = sprite.header.width;
   stack.height = sprite.header.height;
   stack.layers = layersOf(sprite, 0);
   for (size_t frame = 1; frame < sprite.frames.size(); ++frame)
   {
      stack.laterFrames.push_back(layersOf(sprite, frame));
   }
   return stack;
}
}  // namespace

std::expected<LayerStack, std::string> readAseprite(std::span<const uint8_t> bytes)
{
   ByteReader in(bytes, ByteReader::Order::LittleEndian);
   in.seek(4);
   if ((in.u16() != fileMagic) || (bytes.size() < headerBytes))
   {
      return std::unexpected("Not an Aseprite file");
   }
   in.seek(0);
   Sprite sprite;
   sprite.header = readFileHeader(in);
   const bool isKnownDepth =
      (sprite.header.depth == rgbaDepth) || (sprite.header.depth == grayscaleDepth) || (sprite.header.depth == indexedDepth);
   if (!isKnownDepth)
   {
      return std::unexpected("The Aseprite file has an unknown colour mode");
   }
   for (int frame = 0; frame < std::max(1, sprite.header.frames); ++frame)
   {
      if (const auto error = readFrame(in, sprite, static_cast<size_t>(frame)))
      {
         return std::unexpected(*error);
      }
   }
   return stackOf(sprite);
}
