#pragma once

#include <map>
#include <string>

#include "editor/panel.h"
#include "editor/texture.h"
#include "plugins/plugin.h"

// A panel a plugin draws. It shows while a loaded plugin offers it.
class ScriptedPanel : public Panel
{
public:
   explicit ScriptedPanel(std::string title) : _title(std::move(title))
   {
   }

   const char* title() const override
   {
      return _title.c_str();
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Right;
   }

   bool needsProject() const override
   {
      return false;
   }

   void draw(Editor& editor) override;

private:
   std::string _title;
   std::map<std::string, Texture> _images;  // by file, loaded once
   friend class ImGuiPanelUi;
};
