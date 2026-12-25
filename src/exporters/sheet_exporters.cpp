#include "exporters/sheet_exporters.h"

#include "exporters/aseprite_sheet.h"
#include "exporters/engine_spriteset.h"

std::string_view EngineSpritesetExporter::id() const
{
   return "engine";
}

std::string_view EngineSpritesetExporter::label() const
{
   return "Engine spriteset (sheet + animations JSON)";
}

std::vector<std::string_view> EngineSpritesetExporter::fileKinds() const
{
   return {".png", ".json"};
}

bool EngineSpritesetExporter::isChosen(const ExportSettings& settings) const
{
   return settings.engineSpriteset;
}

void EngineSpritesetExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.engineSpriteset = isChosen;
}

bool EngineSpritesetExporter::drawsSheet() const
{
   return true;
}

void EngineSpritesetExporter::exportSkin(ExportJob& job) const
{
   job.writeSheetImageOnce();
   const ExportSettings& settings = job.settings();
   const std::string texture = settings.engineTexture.empty() ? job.sheetImageFile() : settings.engineTexture;
   job.writeJson(job.folder() / (settings.sheetName + "_animations.json"), engineAnimationsJson(job.sheetRows(), job.sheet(), texture));
}

std::string_view AsepriteSheetExporter::id() const
{
   return "aseprite";
}

std::string_view AsepriteSheetExporter::label() const
{
   return "Aseprite / TexturePacker JSON";
}

std::vector<std::string_view> AsepriteSheetExporter::fileKinds() const
{
   return {".png", ".aseprite.json"};
}

bool AsepriteSheetExporter::isChosen(const ExportSettings& settings) const
{
   return settings.asepriteSheet;
}

void AsepriteSheetExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.asepriteSheet = isChosen;
}

bool AsepriteSheetExporter::drawsSheet() const
{
   return true;
}

void AsepriteSheetExporter::exportSkin(ExportJob& job) const
{
   job.writeSheetImageOnce();
   job.writeJson(
      job.folder() / (job.settings().sheetName + ".aseprite.json"), asepriteSheetJson(job.sheetRows(), job.sheet(), job.sheetImageFile())
   );
}
