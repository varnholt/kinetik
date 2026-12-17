#pragma once

#include "exporters/exporter.h"

// An animated GIF of each animation, in `gif/`.
class GifExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;
};

// Each sprite frame as a PNG, in `frames/<animation>/`.
class SpriteFramesExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;
};

// Each frame of the large art as a PNG, in `large/<animation>/`.
class LargeFramesExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;
};
