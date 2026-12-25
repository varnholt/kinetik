#pragma once

#include "exporters/exporter.h"

// The sprite sheet of every animation with the engine's animation JSON next to it.
class EngineSpritesetExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   bool drawsSheet() const override;
   void exportSkin(ExportJob& job) const override;
};

// The same sprite sheet with Aseprite's JSON, which TexturePacker and many engines read.
class AsepriteSheetExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   bool drawsSheet() const override;
   void exportSkin(ExportJob& job) const override;
};
