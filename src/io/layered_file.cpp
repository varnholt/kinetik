#include "io/layered_file.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <vector>

#include "io/aseprite_reader.h"
#include "io/psd_reader.h"

namespace
{
std::string lowerExtension(const std::filesystem::path& path)
{
   std::string extension = path.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return extension;
}

bool isPhotoshopFile(const std::filesystem::path& path)
{
   return lowerExtension(path) == ".psd";
}

bool isAsepriteFile(const std::filesystem::path& path)
{
   const std::string extension = lowerExtension(path);
   return (extension == ".aseprite") || (extension == ".ase");
}
}  // namespace

const std::vector<std::string>& layeredFileKinds()
{
   static const std::vector<std::string> kinds{".psd", ".aseprite", ".ase"};
   return kinds;
}

bool isLayeredFile(const std::filesystem::path& path)
{
   return isPhotoshopFile(path) || isAsepriteFile(path);
}

std::expected<LayeredImage, std::string> loadLayeredFile(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   if (!in)
   {
      return std::unexpected("Cannot open " + path.string());
   }
   const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
   const auto stack = isAsepriteFile(path) ? readAseprite(bytes) : readPsd(bytes);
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
