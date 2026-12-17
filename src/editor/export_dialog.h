#pragma once

#include <string>

class Editor;
struct ExportReport;
struct ExportSettings;

// The Export dialog: where the files go, which files to write, and the result of the export.
class ExportDialog
{
public:
   void open()
   {
      _openRequested = true;
   }

   void draw(Editor& editor);
   void setLastReport(const ExportReport& report);

private:
   void drawDestination(Editor& editor);
   void drawFiles(Editor& editor);
   void drawGifScale(ExportSettings& e);
   void drawSkinChoice(Editor& editor);
   void drawResult(Editor& editor);
   void drawButtons(Editor& editor);

   bool _openRequested = false;
   int _written = -1;
   std::string _lastError;
};
