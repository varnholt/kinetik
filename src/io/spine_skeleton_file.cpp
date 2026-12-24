#include "io/spine_skeleton_file.h"

#include <fstream>
#include <iterator>
#include <vector>

#include "io/spine_binary.h"

namespace
{
constexpr const char* binaryExtension = ".skel";

std::vector<uint8_t> readBytes(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

SpineLoadResult loadSpineBinary(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings)
{
   if (!std::filesystem::is_regular_file(path))
   {
      return {.error = "Cannot open " + path.string()};
   }
   auto root = spineJsonFromBinary(readBytes(path));
   if (!root)
   {
      return {.error = path.filename().string() + " is " + root.error()};
   }
   return spineDocumentFrom(std::move(*root), path, timings);
}

bool saveSpineBinary(const SpineDocument& document, const std::filesystem::path& path, std::string& error)
{
   const auto bytes = spineBinaryFromJson(toSpineJson(document));
   if (!bytes)
   {
      error = "The character " + bytes.error();
      return false;
   }
   std::ofstream out(path, std::ios::binary);
   out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
   if (!out)
   {
      error = "Cannot write " + path.string();
      return false;
   }
   return true;
}
}  // namespace

bool isSpineBinaryFile(const std::filesystem::path& path)
{
   return path.extension() == binaryExtension;
}

SpineLoadResult loadSpineSkeleton(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings)
{
   return isSpineBinaryFile(path) ? loadSpineBinary(path, timings) : loadSpineJson(path, timings);
}

bool saveSpineSkeleton(const SpineDocument& document, const std::filesystem::path& path, std::string& error)
{
   if (isSpineBinaryFile(path))
   {
      return saveSpineBinary(document, path, error);
   }
   if (!saveSpineJson(document, path))
   {
      error = "Cannot write " + path.string();
      return false;
   }
   return true;
}
