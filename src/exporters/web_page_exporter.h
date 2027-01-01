#pragma once

#include "exporters/exporter.h"

// A web page that plays the character: `<skeleton name>.html`, one file with the pictures, the
// movement and a small player in it. It needs no server and loads nothing.
class WebPageExporter : public Exporter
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
