#pragma once

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>

#include "plugins/plugin_manager.h"

class Editor;

// The plugins inside the editor: it is their host (edits become undo steps, the picked animation,
// the open project), and it offers their commands, importers and panels to the editor. The
// editor's entries stay after a plugin is disabled or reloaded; they look up the plugin's current
// function each time and are disabled while no plugin offers them.
class EditorPlugins : public PluginHost
{
public:
   explicit EditorPlugins(Editor& editor);
   ~EditorPlugins() override;

   // The user's plugin folder, and the "plugins" folder next to the open project.
   std::vector<std::filesystem::path> defaultFolders() const;
   void load(const std::vector<std::filesystem::path>& folders);
   void reload();
   void setEnabled(Plugin& plugin, bool isEnabled);
   // Loads the default folders again when another project was opened; called once per frame.
   void followProject();

   PluginManager& manager()
   {
      return _manager;
   }

   // The command, importer or panel of a loaded plugin with this name, or null.
   const PluginCommand* findCommand(const std::string& name) const;
   const PluginImporter* findImporter(const std::string& name) const;
   const PluginPanel* findPanel(const std::string& title) const;

   void runCommand(const std::string& name);
   void runImporter(const std::string& name, const std::vector<std::filesystem::path>& files);
   void drawPanel(const std::string& title, PanelUi& ui);

   Project* project() override;
   std::string selectedAnimation() override;
   void edit(const std::string& label, const std::function<void()>& change) override;
   void addParts(const std::vector<std::filesystem::path>& files) override;
   void showStatus(const std::string& message) override;

private:
   // Adds the editor entries for contributions the editor does not know yet.
   void offerContributions();
   void offerCommand(Plugin& plugin, const PluginCommand& command);
   void offerImporter(const PluginImporter& importer);
   void offerPanel(const PluginPanel& panel);
   Plugin* ownerOf(const std::string& kind, const std::string& name) const;
   // Runs a plugin's function and shows a new error of the plugin in the status bar.
   void runReportingErrors(const std::string& kind, const std::string& name, const std::function<void()>& run);

   Editor& _editor;
   PluginManager _manager;
   std::set<std::string> _offeredCommands;
   std::set<std::string> _offeredImporters;
   std::set<std::string> _offeredPanels;
   std::optional<std::filesystem::path> _projectFile;  // of the project the folders were chosen for; none: not loaded yet
};

// The chord of a shortcut like "Ctrl+Shift+M" (letters, digits and F1 to F12 with Ctrl, Shift
// and Alt); 0 when it cannot be read.
ImGuiKeyChord parseShortcut(const std::string& shortcut);
