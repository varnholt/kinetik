#pragma once

#include "exporters/exporter.h"

// Smooth, full-resolution PNG frames of each animation, in `sequence/<animation>/`, for video
// editors and engines that play image sequences.
class PngSequenceExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   OutputStyle style() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;
};

// A smooth video of each animation, in `video/`: MP4, WebM or animated PNG.
class VideoExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   OutputStyle style() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportAnimation(ExportJob& job, const Animation& animation) const override;
};
