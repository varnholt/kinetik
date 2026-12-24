#pragma once

#include "editor/panel.h"

// The plugins found in the plugin folders: what each one is, whether it is on, what went wrong,
// and a button to load them all again after changing a script.
class PluginsPanel : public Panel
{
public:
   static constexpr const char* windowName = "Plugins";

   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::RightLower;
   }

   bool needsProject() const override
   {
      return false;
   }

   void draw(Editor& editor) override;

   // Each plugin with its on/off switch and its messages, then the plugin folders; shared with
   // Preferences.
   static void drawPluginList(Editor& editor);
};
