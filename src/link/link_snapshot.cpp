#include "link/link_snapshot.h"

#include <stb_image_write.h>

#include "core/mesh_binding.h"
#include "exporters/spine_runtime_exporter.h"
#include "exporters/texture_atlas.h"

namespace
{
constexpr int bytesPerPixel = 4;

std::string pngBytes(const Image& image)
{
   std::string bytes;
   const auto append = [](void* context, void* data, int size)
   { static_cast<std::string*>(context)->append(static_cast<const char*>(data), static_cast<size_t>(size)); };
   stbi_write_png_to_func(append, &bytes, image.width, image.height, bytesPerPixel, image.pixels.data(), image.width * bytesPerPixel);
   return bytes;
}

// Every part image any skin uses that is loaded; the export reports the missing ones.
std::vector<NamedImage> loadedPartImages(const Project& project)
{
   std::vector<NamedImage> images;
   for (const std::string& name : project.spine.rig.imageNames())
   {
      if (const Image* image = project.image(name))
      {
         images.push_back({name, image, !isMeshImage(project.spine.rig, name)});
      }
   }
   return images;
}
}  // namespace

LinkSnapshot makeLinkSnapshot(const Project& project, uint64_t revision)
{
   LinkSnapshot snapshot;
   snapshot.revision = revision;
   snapshot.name = runtimeSkeletonName(project);
   snapshot.skeleton = runtimeSkeleton(project).dump();
   const TextureAtlas atlas = packAtlas(loadedPartImages(project), project.settings.exports.atlas);
   std::vector<std::string> pageFiles;
   for (size_t page = 0; page < atlas.pages.size(); ++page)
   {
      pageFiles.push_back(atlasPageFileName(snapshot.name, page));
      snapshot.pages.push_back({pageFiles.back(), pngBytes(atlas.pages[page])});
   }
   snapshot.atlas = atlasText(atlas, pageFiles);
   return snapshot;
}
