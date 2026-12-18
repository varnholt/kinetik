#pragma once

#include <functional>
#include <string>
#include <vector>

#include "exporters/exporter.h"

// An export format a plugin brings: its texts, and functions that do the writing. Whether it is
// chosen is kept in the project's export settings by its id.
struct PluginExporterSpec
{
   std::string id;
   std::string label;
   std::vector<std::string> fileKinds;
   OutputStyle style = OutputStyle::PixelArt;
   std::function<void(ExportJob& job)> exportSkin;
   std::function<void(ExportJob& job, const Animation& animation)> exportAnimation;
};

class PluginExporter : public Exporter
{
public:
   explicit PluginExporter(PluginExporterSpec spec);

   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   OutputStyle style() const override;
   bool runsOnAnyThread() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportSkin(ExportJob& job) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;

private:
   PluginExporterSpec _spec;
};

// Adds a plugin's format to the registry; an error when its id is empty or taken.
std::string addPluginExporter(PluginExporterSpec spec);

// A path inside the export folder for a plugin's file, or empty when `relative` would leave it.
std::filesystem::path pathInExportFolder(const ExportJob& job, const std::string& relative);

// The animation of the export called `name`, or null.
const Animation* findJobAnimation(const ExportJob& job, const std::string& name);

// Writes a plugin's text file inside the export folder and notes it in the report.
bool writeJobText(ExportJob& job, const std::string& relative, const std::string& text);

// Writes sprite `index` of `animation` (as the export merges and mirrors them) as a PNG inside
// the export folder and notes it in the report.
bool writeJobSprite(ExportJob& job, const Animation& animation, int index, const std::string& relative);
