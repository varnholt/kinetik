#include "io/spine_skeleton_file.h"

#include <optional>
#include <vector>

#include "core/mesh_binding.h"
#include "io/file_bytes.h"
#include "io/file_kinds.h"
#include "io/json_member.h"
#include "io/spine_43.h"
#include "io/spine_binary.h"

namespace
{
constexpr const char* binaryExtension = ".skel";
constexpr const char* binarySpineVersion = "4.2.00";

SpineLoadResult loadSpineBinary(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings)
{
   const std::optional<std::vector<uint8_t>> bytes = std::filesystem::is_regular_file(path) ? readFileBytes(path) : std::nullopt;
   if (!bytes)
   {
      return {.error = "Cannot open " + path.string()};
   }
   auto root = spineJsonFromBinary(*bytes);
   if (!root)
   {
      return {.error = path.filename().string() + " is " + root.error()};
   }
   return spineDocumentFrom(std::move(*root), path, timings);
}

bool saveSpineBinary(const SpineDocument& document, const std::filesystem::path& path, std::string& error)
{
   if (!document.rig.sliders.empty())
   {
      error = "The character has sliders, a feature of Spine 4.3, which a binary skeleton of Spine 4.2 cannot hold; save it as Spine JSON";
      return false;
   }
   SpineDocument written = document;
   // A character made in Kinetik has no file it came from, and so no version.
   const bool hasFile = written.original.is_object();
   if (hasFile && keepsConstraintsInOneList(memberOrEmptyObject(written.original, "skeleton").value("spine", "")))
   {
      // Kinetik writes binary skeletons of Spine 4.2 only; what that cannot hold must not vanish.
      written.original["skeleton"]["spine"] = binarySpineVersion;
      OrderedJson reduced = toSpineJson(written);
      if (unlinkMeshesOfOtherSlots(written.rig) || !withoutNewerFeatures(reduced).empty())
      {
         error = "The character uses features of Spine 4.3, which a binary skeleton of Spine 4.2 cannot hold; save it as Spine JSON";
         return false;
      }
   }
   const auto bytes = spineBinaryFromJson(toSpineJson(written));
   if (!bytes)
   {
      error = "The character " + bytes.error();
      return false;
   }
   if (!writeFileBytes(path, *bytes))
   {
      error = "Cannot write " + path.string();
      return false;
   }
   return true;
}
}  // namespace

bool isSpineBinaryFile(const std::filesystem::path& path)
{
   return hasFileKind(path, {binaryExtension});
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
