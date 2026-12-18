#include "exporters/spine_runtime_exporter.h"

#include <algorithm>
#include <fstream>

#include "exporters/texture_atlas.h"
#include "io/spine_json.h"

namespace
{
constexpr const char* unnamedSkeleton = "skeleton";

std::string skeletonName(const Project& project)
{
   const std::string stem = project.skeletonFile().stem().string();
   return stem.empty() ? std::string(unnamedSkeleton) : stem;
}

std::string pageFileName(const std::string& name, size_t page)
{
   return (page == 0) ? (name + ".png") : (name + "_" + std::to_string(page + 1) + ".png");
}

// The skeleton as a game sees it: the pixel grid marker, an editing aid, starts hidden.
OrderedJson runtimeSkeleton(const Project& project)
{
   OrderedJson json = toSpineJson(project.spine);
   const int marker = project.markerSlot();
   if ((marker < 0) || !json.contains("slots"))
   {
      return json;
   }
   for (OrderedJson& slot : json["slots"])
   {
      if (slot.value("name", "") == project.spine.rig.slots[marker].name)
      {
         slot.erase("attachment");
      }
   }
   return json;
}

// True when a mesh of the rig shows the image `name`.
bool isMeshImage(const Rig& rig, const std::string& name)
{
   bool isMesh = false;
   auto look = [&](const RegionAttachment& attachment) { isMesh = isMesh || (attachment.mesh && (attachment.imageName() == name)); };
   for (const SlotData& slot : rig.slots)
   {
      std::ranges::for_each(slot.attachments, look);
   }
   for (const Skin& skin : rig.skins)
   {
      for (const SkinAttachment& entry : skin.attachments)
      {
         look(entry.attachment);
      }
   }
   return isMesh;
}

// Every part image any skin uses: the runtime needs all of them in the atlas.
std::vector<NamedImage> partImages(ExportJob& job)
{
   const Project& project = job.project();
   std::vector<NamedImage> images;
   for (const std::string& name : project.spine.rig.imageNames())
   {
      const Image* image = project.image(name);
      if (image == nullptr)
      {
         job.addError("The part image " + name + " is missing, so the atlas lacks it");
         continue;
      }
      images.push_back({name, image, !isMeshImage(project.spine.rig, name)});
   }
   return images;
}
}  // namespace

std::string_view SpineRuntimeExporter::id() const
{
   return "spine";
}

std::string_view SpineRuntimeExporter::label() const
{
   return "Spine JSON + texture atlas";
}

std::vector<std::string_view> SpineRuntimeExporter::fileKinds() const
{
   return {".json", ".atlas", ".png"};
}

OutputStyle SpineRuntimeExporter::style() const
{
   return OutputStyle::Smooth;
}

bool SpineRuntimeExporter::isChosen(const ExportSettings& settings) const
{
   return settings.spineRuntime;
}

void SpineRuntimeExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.spineRuntime = isChosen;
}

void SpineRuntimeExporter::exportSkin(ExportJob& job) const
{
   // The skeleton and its atlas hold every skin; with every skin exported, the main folder has them.
   if (job.settings().everySkin && (job.skin() != defaultSkin))
   {
      return;
   }
   const Project& project = job.project();
   const std::string name = skeletonName(project);
   const TextureAtlas atlas = packAtlas(partImages(job), job.settings().atlas);
   std::vector<std::string> pageFiles;
   for (size_t page = 0; page < atlas.pages.size(); ++page)
   {
      pageFiles.push_back(pageFileName(name, page));
      job.writePng(atlas.pages[page], job.folder() / pageFiles.back());
   }
   const auto atlasPath = job.folder() / (name + ".atlas");
   std::ofstream out(atlasPath);
   out << atlasText(atlas, pageFiles);
   job.record(static_cast<bool>(out), atlasPath);

   const auto skeletonPath = job.folder() / (name + ".json");
   std::error_code error;
   if (std::filesystem::equivalent(skeletonPath, project.skeletonFile(), error))
   {
      job.addError("The export folder holds the project's own skeleton file; choose another folder so it is not overwritten");
      return;
   }
   job.writeJson(skeletonPath, runtimeSkeleton(project));
}
