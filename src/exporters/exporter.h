#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/project.h"
#include "exporters/frame_strip.h"
#include "pixel/frame_renderer.h"

// What an export wrote, and what went wrong.
struct ExportReport
{
   std::vector<std::filesystem::path> written;
   std::vector<std::string> errors;
};

// Notes a file as written, or as an error when `isWritten` is false.
void record(ExportReport& report, bool isWritten, const std::filesystem::path& path);

// One skin's export: the project, the animations, the folder, and what the formats share. Each
// format writes its files through it, so they all land in the same report.
class ExportJob
{
public:
   ExportJob(
      const Project& project,
      const std::vector<const Animation*>& animations,
      int skin,
      std::filesystem::path folder,
      ExportReport& report
   );

   const Project& project() const
   {
      return _project;
   }

   const ExportSettings& settings() const
   {
      return _project.settings.exports;
   }

   const std::vector<const Animation*>& animations() const
   {
      return _animations;
   }

   int skin() const
   {
      return _skin;
   }

   const std::filesystem::path& folder() const
   {
      return _folder;
   }

   // Notes a file as written, or as an error when `isWritten` is false.
   void record(bool isWritten, const std::filesystem::path& path);
   void writeJson(const std::filesystem::path& path, const nlohmann::ordered_json& json);
   void writePng(const Image& image, const std::filesystem::path& path);

   // The sprite sheet of every animation, rendered and packed once for all sheet formats.
   const std::vector<SheetRow>& sheetRows();
   const PackedSheet& sheet();
   // The file name of the sheet image, from the export settings.
   std::string sheetImageFile() const;
   // Writes the sheet image the first time a format asks for it; the formats that need it share it.
   void writeSheetImageOnce();

   // The exported sprites of one animation, rendered once for every format that needs them.
   const SpriteFrames& sprites(const Animation& animation);

private:
   const Project& _project;
   const std::vector<const Animation*>& _animations;
   int _skin;
   std::filesystem::path _folder;
   ExportReport& _report;
   std::optional<std::vector<SheetRow>> _sheetRows;
   std::optional<PackedSheet> _sheet;
   bool _isSheetImageWritten = false;
   const Animation* _spritesOf = nullptr;
   SpriteFrames _sprites;
};

// A kind of file Kinetik exports, like GIFs or a sprite sheet with its JSON. The export dialog
// shows one checkbox per exporter, and every export runs the chosen ones: first exportSkin, then
// exportAnimation for each animation. Register new ones in exporter_registry.cpp.
class Exporter
{
public:
   virtual ~Exporter() = default;

   // Short and stable, for scripts: "gif".
   virtual std::string_view id() const = 0;
   // What the export dialog shows: "GIF per animation".
   virtual std::string_view label() const = 0;
   // The file extensions written, like ".gif".
   virtual std::vector<std::string_view> fileKinds() const = 0;

   // Whether the project's export settings ask for this format.
   virtual bool isChosen(const ExportSettings& settings) const = 0;
   virtual void setChosen(ExportSettings& settings, bool isChosen) const = 0;

   // Writes what belongs to the whole skin, like a sheet of every animation.
   virtual void exportSkin(ExportJob& job) const;
   // Writes what belongs to one animation, like its GIF.
   virtual void exportAnimation(ExportJob& job, const Animation& animation) const;
};
