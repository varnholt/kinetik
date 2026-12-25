#include "exporters/export_all.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <string_view>

#include "exporters/exporter_registry.h"
#include "exporters/gif_export.h"
#include "pixel/frame_renderer.h"

namespace
{
// A file name from a mix's label: letters and digits kept, every other run of characters one '_'.
std::string fileNameOf(const std::string& label)
{
   std::string name;
   bool isGap = false;
   for (const char c : label)
   {
      if (std::isalnum(static_cast<unsigned char>(c)) || (c == '-'))
      {
         if (isGap && !name.empty())
         {
            name += '_';
         }
         name += c;
         isGap = false;
      }
      else
      {
         isGap = true;
      }
   }
   return name;
}

// Skin names may hold folders ("outfits/armour"), but no characters a file system refuses.
std::string folderNameOf(const std::string& skinName)
{
   std::string name = skinName;
   for (char& c : name)
   {
      if (std::string_view("<>:\"|?*\\").find(c) != std::string_view::npos)
      {
         c = '_';
      }
   }
   return name;
}

void exportSkin(
   const Project& project,
   const std::vector<const Animation*>& animations,
   int skin,
   const std::vector<const Exporter*>& chosen,
   ExportProgress& progress,
   const std::function<void()>& onSheetRowDrawn,
   ExportReport& report
)
{
   const std::filesystem::path folder = skinExportFolder(project, skin);
   std::error_code error;
   std::filesystem::create_directories(folder, error);
   if (error)
   {
      report.errors.push_back("Cannot create " + folder.string() + ": " + error.message());
      return;
   }
   ExportJob job(project, animations, skin, folder, report, onSheetRowDrawn);
   for (const Exporter* exporter : chosen)
   {
      exporter->exportSkin(job);
   }
   for (const Animation* animation : animations)
   {
      if (progress.isCancelled)
      {
         return;
      }
      for (const Exporter* exporter : chosen)
      {
         exporter->exportAnimation(job, *animation);
      }
      ++progress.done;
   }
}
}  // namespace

std::filesystem::path skinExportFolder(const Project& project, int skin)
{
   const std::filesystem::path folder = project.resolve(project.settings.exports.folder);
   return (skin == defaultSkin) ? folder : (folder / folderNameOf(project.spine.rig.skinName(skin))).lexically_normal();
}

std::vector<int> skinsToExport(const Project& project, int shownSkin)
{
   if (!project.settings.exports.everySkin)
   {
      return {shownSkin};
   }
   std::vector<int> skins{defaultSkin};
   for (size_t i = 0; i < project.spine.rig.skins.size(); ++i)
   {
      skins.push_back(static_cast<int>(i));
   }
   return skins;
}

std::vector<const Exporter*> chosenExporters(const ExportSettings& settings)
{
   std::vector<const Exporter*> chosen;
   for (const auto& exporter : exporters())
   {
      if (exporter->isChosen(settings))
      {
         chosen.push_back(exporter.get());
      }
   }
   return chosen;
}

ExportReport exportAnimations(const Project& project, const std::vector<const Animation*>& animations, const std::vector<int>& skins)
{
   ExportProgress progress;
   return exportAnimations(project, animations, skins, chosenExporters(project.settings.exports), progress);
}

ExportReport exportAnimations(
   const Project& project,
   const std::vector<const Animation*>& animations,
   const std::vector<int>& skins,
   const std::vector<const Exporter*>& chosen,
   ExportProgress& progress
)
{
   const bool drawsSheet = std::ranges::any_of(chosen, [](const Exporter* exporter) { return exporter->drawsSheet(); });
   const size_t stepsPerAnimation = drawsSheet ? 2 : 1;
   progress.total = static_cast<int>(animations.size() * skins.size() * stepsPerAnimation);
   // A sheet that only a script draws is not counted: the total does not know of it.
   const std::function<void()> countSheetRow = drawsSheet ? std::function<void()>([&progress] { ++progress.done; }) : nullptr;
   ExportReport report;
   for (int skin : skins)
   {
      if (progress.isCancelled)
      {
         break;
      }
      exportSkin(project, animations, skin, chosen, progress, countSheetRow, report);
   }
   return report;
}

std::filesystem::path mixGifPath(const Project& project, const MixSetup& mix, int skin)
{
   const std::string name = fileNameOf(mixLabel(mix, project.spine.animations));
   return skinExportFolder(project, skin) / "gif" / ("mix_" + (name.empty() ? std::string("unnamed") : name) + ".gif");
}

ExportReport exportMixGifs(const Project& project, const std::vector<const MixSetup*>& mixes, int skin)
{
   const ExportSettings& e = project.settings.exports;
   ExportReport report;
   for (const MixSetup* mix : mixes)
   {
      const SpriteFrames sprites = renderMixSprites(project, *mix, skin, e.mergeIdenticalFrames);
      if (sprites.frames.empty())
      {
         report.errors.push_back("The mix " + mixLabel(*mix, project.spine.animations) + " plays no animation");
         continue;
      }
      const std::filesystem::path path = mixGifPath(project, *mix, skin);
      record(report, saveAnimatedGif(path, sprites.frames, sprites.durationsMs, e.gifScale, e.gifBackground), path);
   }
   return report;
}
