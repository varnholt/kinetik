#pragma once

#include "exporters/exporter.h"

// What a game's Spine runtime loads: the skeleton as Spine JSON, and the part images packed
// into texture pages with Spine's .atlas file. Named after the skeleton: `<name>.json`,
// `<name>.atlas`, `<name>.png` (more pages: `<name>_2.png`, ...).
class SpineRuntimeExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   OutputStyle style() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportSkin(ExportJob& job) const override;
};
