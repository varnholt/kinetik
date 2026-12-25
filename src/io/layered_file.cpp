#include "io/layered_file.h"

#include <optional>
#include <vector>

#include "io/aseprite_reader.h"
#include "io/file_bytes.h"
#include "io/file_kinds.h"
#include "io/psd_reader.h"

namespace
{
bool isAsepriteFile(const std::filesystem::path& path)
{
   static const std::vector<std::string> asepriteKinds{".aseprite", ".ase"};
   return hasFileKind(path, asepriteKinds);
}
}  // namespace

const std::vector<std::string>& layeredFileKinds()
{
   static const std::vector<std::string> kinds{".psd", ".aseprite", ".ase"};
   return kinds;
}

bool isLayeredFile(const std::filesystem::path& path)
{
   return hasFileKind(path, layeredFileKinds());
}

std::expected<LayeredImage, std::string> loadLayeredFile(const std::filesystem::path& path)
{
   const std::optional<std::vector<uint8_t>> bytes = readFileBytes(path);
   if (!bytes)
   {
      return std::unexpected("Cannot open " + path.string());
   }
   const auto stack = isAsepriteFile(path) ? readAseprite(*bytes) : readPsd(*bytes);
   if (!stack)
   {
      return std::unexpected(path.filename().string() + ": " + stack.error());
   }
   LayeredImage drawing = partsOf(*stack);
   drawing.isPixelArt = isAsepriteFile(path);
   if (drawing.layers.empty())
   {
      return std::unexpected(path.filename().string() + " has no visible layers with pixels on them");
   }
   return drawing;
}
