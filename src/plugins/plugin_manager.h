#pragma once

#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "plugins/plugin.h"

// Finds the plugins in plugin folders, loads them and keeps them: Lua scripts (.lua) and
// compiled add-ons (.dll, .so or .dylib). A plugin that fails to load stays listed with its
// error; it never stops the others or the program.
class PluginManager
{
public:
   // `host` is the editor, or null on the command line (then plugins can only export).
   explicit PluginManager(PluginHost* host);
   ~PluginManager();

   // Loads the plugins in `folders` (missing ones are skipped), after unloading the ones before.
   void loadFolders(const std::vector<std::filesystem::path>& folders);
   // Loads every plugin again from the same folders, e.g. after a script changed.
   void reload();

   const std::vector<std::unique_ptr<Plugin>>& plugins() const
   {
      return _plugins;
   }

   // The plugin from this file, or null.
   Plugin* find(const std::filesystem::path& file) const;

   // Unloads a plugin but keeps it listed, or loads it again.
   void setEnabled(Plugin& plugin, bool isEnabled);

   // Plugins with these names are listed but not loaded when their folders load.
   void setDisabledNames(std::set<std::string> names)
   {
      _disabledNames = std::move(names);
   }

   // The plugin folder of the user: %APPDATA%/kinetik/plugins, ~/Library/Application
   // Support/kinetik/plugins or $XDG_CONFIG_HOME/kinetik/plugins (~/.config/...).
   static std::filesystem::path userFolder();

private:
   void loadFile(const std::filesystem::path& file);

   PluginHost* _host;
   std::vector<std::filesystem::path> _folders;
   std::vector<std::unique_ptr<Plugin>> _plugins;
   std::set<std::string> _disabledNames;
};
