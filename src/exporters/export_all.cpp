#include "exporters/export_all.h"

#include <cctype>
#include <fstream>
#include <string_view>

#include "exporters/aseprite_sheet.h"
#include "exporters/engine_spriteset.h"
#include "exporters/frame_strip.h"
#include "exporters/gif_export.h"
#include "pixel/frame_renderer.h"

namespace
{
bool writeJson(const std::filesystem::path& path, const nlohmann::ordered_json& json)
{
   std::ofstream out(path);
   out << json.dump(1) << '\n';
   return static_cast<bool>(out);
}

void record(ExportReport& report, bool ok, const std::filesystem::path& path)
{
   if (ok)
   {
      report.written.push_back(path);
   }
   else
   {
      report.errors.push_back("Could not write " + path.string());
   }
}

std::string frameFileName(const std::string& name, int index)
{
   char number[16];
   std::snprintf(number, sizeof(number), "_%02d.png", index);
   return name + number;
}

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

void exportSheets(const Project& project, const std::vector<SheetRow>& rows, const std::filesystem::path& folder, ExportReport& report)
{
   const ExportSettings& e = project.settings.exports;
   const PackedSheet sheet = packRows(rows);
   const std::string imageFile = e.sheetName + ".png";
   record(report, savePng(sheet.image, folder / imageFile), folder / imageFile);
   if (e.engineSpriteset)
   {
      const auto path = folder / (e.sheetName + "_animations.json");
      record(report, writeJson(path, engineAnimationsJson(rows, sheet, e.engineTexture)), path);
   }
   if (e.asepriteSheet)
   {
      const auto path = folder / (e.sheetName + ".aseprite.json");
      record(report, writeJson(path, asepriteSheetJson(rows, sheet, imageFile)), path);
   }
}

void exportPerAnimation(
   const Project& project,
   const Animation& animation,
   int skin,
   const std::filesystem::path& folder,
   ExportReport& report
)
{
   const ExportSettings& e = project.settings.exports;
   const SpriteFrames sprites = renderAnimationSprites(project, animation, skin, e.mergeIdenticalFrames);
   if (e.gifs)
   {
      const auto path = folder / "gif" / (animation.name + ".gif");
      record(report, saveAnimatedGif(path, sprites.frames, sprites.durationsMs, e.gifScale, e.gifBackground), path);
   }
   if (e.spriteFrames)
   {
      for (size_t i = 0; i < sprites.frames.size(); ++i)
      {
         const auto path = folder / "frames" / animation.name / frameFileName(animation.name, static_cast<int>(i));
         record(report, savePng(sprites.frames[i], path), path);
      }
   }
   if (e.largeFrames)
   {
      const CellLayout cell = project.cellOf(&animation);
      for (int f = 0; f < animation.frameCount; ++f)
      {
         const auto path = folder / "large" / animation.name / frameFileName(animation.name, f);
         record(report, savePng(renderLarge(project, samplePose(project.spine.rig, animation, f), cell, skin, true), path), path);
      }
   }
}

void exportSkin(const Project& project, const std::vector<const Animation*>& animations, int skin, ExportReport& report)
{
   const std::filesystem::path folder = skinExportFolder(project, skin);
   std::error_code error;
   std::filesystem::create_directories(folder, error);
   if (error)
   {
      report.errors.push_back("Cannot create " + folder.string() + ": " + error.message());
      return;
   }
   const ExportSettings& e = project.settings.exports;
   if (e.engineSpriteset || e.asepriteSheet)
   {
      exportSheets(project, buildSheetRows(project, animations, skin), folder, report);
   }
   for (const Animation* animation : animations)
   {
      exportPerAnimation(project, *animation, skin, folder, report);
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

ExportReport exportAnimations(const Project& project, const std::vector<const Animation*>& animations, const std::vector<int>& skins)
{
   ExportReport report;
   for (int skin : skins)
   {
      exportSkin(project, animations, skin, report);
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
