#pragma once

#include <optional>
#include <set>
#include <string>

#include "editor/panel.h"

class Editor;
class Exporter;
struct ExportReport;
struct ExportSettings;

// The Export dialog: where the files go, which files to write, and the result of the export.
class ExportDialog : public Panel
{
public:
   static constexpr const char* windowName = "Export";

   const char* title() const override
   {
      return windowName;
   }

   void open()
   {
      _openRequested = true;
   }

   void draw(Editor& editor) override;
   void setLastReport(const ExportReport& report);

private:
   void drawDestination(Editor& editor);
   void drawFiles(Editor& editor);
   void drawPresets(ExportSettings& e);
   void drawAnimationChoice(Editor& editor);
   std::set<std::string> chosenAnimations(Editor& editor) const;
   void drawFormats(ExportSettings& e, bool isSmooth);
   void drawFormatExtras(ExportSettings& e, const Exporter& exporter);
   void drawGifScale(ExportSettings& e);
   void drawVideoFormat(ExportSettings& e);
   void drawAtlasOptions(ExportSettings& e);
   void drawSmoothSize(ExportSettings& e);
   void drawVideoLength(ExportSettings& e);
   void drawPixelArtOptions(ExportSettings& e);
   void drawSkinChoice(Editor& editor);
   void drawResult(Editor& editor);
   void drawButtons(Editor& editor);

   bool _openRequested = false;
   std::set<std::string> _leftOut;  // animations the artist unticked; new ones are exported
   int _written = -1;
   std::string _lastError;
   std::string _lastNote;
   std::optional<bool> _hasFfmpeg;
   float _footerHeight =
      0;  // the result and the buttons below the settings, as last drawn  // checked once per opening, only when a video format needs it
};
