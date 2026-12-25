#include "exporters/exporter.h"

#include <algorithm>
#include <cctype>
#include <fstream>

ExportJob::ExportJob(
   const Project& project,
   const std::vector<const Animation*>& animations,
   int skin,
   std::filesystem::path folder,
   ExportReport& report,
   std::function<void()> onSheetRowDrawn
)
    : _project(project),
      _animations(animations),
      _skin(skin),
      _folder(std::move(folder)),
      _report(report),
      _onSheetRowDrawn(std::move(onSheetRowDrawn))
{
}

void record(ExportReport& report, bool isWritten, const std::filesystem::path& path)
{
   if (isWritten)
   {
      report.written.push_back(path);
   }
   else
   {
      report.errors.push_back("Could not write " + path.string());
   }
}

void ExportJob::record(bool isWritten, const std::filesystem::path& path)
{
   ::record(_report, isWritten, path);
}

bool ExportJob::hasWritten(const std::filesystem::path& path) const
{
   auto folded = [](const std::filesystem::path& file)
   {
      std::string text = file.lexically_normal().generic_string();
      std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return text;
   };
   const std::string wanted = folded(path);
   return std::ranges::any_of(_report.written, [&](const std::filesystem::path& written) { return folded(written) == wanted; });
}

void ExportJob::writeJson(const std::filesystem::path& path, const nlohmann::ordered_json& json)
{
   std::ofstream out(path);
   out << json.dump(1) << '\n';
   record(static_cast<bool>(out), path);
}

void ExportJob::writePng(const Image& image, const std::filesystem::path& path)
{
   record(savePng(image, path), path);
}

void ExportJob::addError(const std::string& error)
{
   _report.errors.push_back(error);
}

void ExportJob::addNote(const std::string& note)
{
   if (std::ranges::find(_report.notes, note) == _report.notes.end())
   {
      _report.notes.push_back(note);
   }
}

const std::vector<SheetRow>& ExportJob::sheetRows()
{
   if (!_sheetRows)
   {
      _sheetRows = buildSheetRows(_project, _animations, _skin, _onSheetRowDrawn);
   }
   return *_sheetRows;
}

const PackedSheet& ExportJob::sheet()
{
   if (!_sheet)
   {
      _sheet = packRows(sheetRows());
   }
   return *_sheet;
}

std::string ExportJob::sheetImageFile() const
{
   return settings().sheetName + ".png";
}

void ExportJob::writeSheetImageOnce()
{
   if (_isSheetImageWritten)
   {
      return;
   }
   _isSheetImageWritten = true;
   writePng(sheet().image, _folder / sheetImageFile());
}

const SpriteFrames& ExportJob::sprites(const Animation& animation)
{
   // Only the latest animation is kept: the formats ask animation by animation.
   if (_spritesOf != &animation)
   {
      _sprites = renderAnimationSprites(_project, animation, _skin, settings().mergeIdenticalFrames);
      _spritesOf = &animation;
   }
   return _sprites;
}

const SmoothFrames& ExportJob::smoothFrames(const Animation& animation)
{
   if (_smoothFramesOf != &animation)
   {
      _smoothFrames = renderSmoothFrames(_project, animation, _skin, settings().smoothScale);
      _smoothFramesOf = &animation;
   }
   return _smoothFrames;
}

OutputStyle Exporter::style() const
{
   return OutputStyle::PixelArt;
}

bool Exporter::runsOnAnyThread() const
{
   return true;
}

bool Exporter::drawsSheet() const
{
   return false;
}

void Exporter::exportSkin(ExportJob&) const
{
}

void Exporter::exportAnimation(ExportJob&, const Animation&) const
{
}
