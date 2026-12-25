#pragma once

#include "editor/panel.h"

// Preferences: the settings that apply to every project, in one place. How the editor looks, the
// live link's port and reach, which plugins are on, and the recent files.
class PreferencesDialog : public Panel
{
public:
   static constexpr const char* windowName = "Preferences";

   const char* title() const override
   {
      return windowName;
   }

   bool needsProject() const override
   {
      return false;
   }

   void open()
   {
      _openRequested = true;
   }

   void draw(Editor& editor) override;

private:
   void drawRecentFiles(Editor& editor);

   bool _openRequested = false;
};
