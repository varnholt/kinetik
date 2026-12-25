#include "plugins/plugin_manager.h"

#include <algorithm>
#include <cstdlib>

#include "io/file_kinds.h"
#include "plugins/native_plugin.h"
#include "plugins/script_plugin.h"

namespace
{
constexpr const char* scriptKind = ".lua";
constexpr const char* folderName = "kinetik";

std::filesystem::path environmentPath(const char* name)
{
   const char* value = std::getenv(name);
   return ((value != nullptr) && (*value != '\0')) ? std::filesystem::path(value) : std::filesystem::path();
}

// The plugin files of a folder, in name order so plugins always load in the same order.
std::vector<std::filesystem::path> pluginFilesIn(const std::filesystem::path& folder)
{
   std::vector<std::filesystem::path> files;
   std::error_code error;
   for (const auto& entry : std::filesystem::directory_iterator(folder, error))
   {
      const std::filesystem::path& path = entry.path();
      if (entry.is_regular_file() && (hasFileKind(path, {scriptKind}) || NativePlugin::isLibraryFile(path)))
      {
         files.push_back(path);
      }
   }
   std::ranges::sort(files);
   return files;
}
}  // namespace

PluginManager::PluginManager(PluginHost* host) : _host(host)
{
}

PluginManager::~PluginManager() = default;

void PluginManager::loadFolders(const std::vector<std::filesystem::path>& folders)
{
   _plugins.clear();
   _folders = folders;
   for (const std::filesystem::path& folder : _folders)
   {
      for (const std::filesystem::path& file : pluginFilesIn(folder))
      {
         loadFile(file);
      }
   }
}

void PluginManager::reload()
{
   const std::vector<std::filesystem::path> folders = _folders;
   loadFolders(folders);
}

Plugin* PluginManager::find(const std::filesystem::path& file) const
{
   const auto it = std::ranges::find_if(_plugins, [&file](const auto& plugin) { return plugin->file() == file; });
   return (it == _plugins.end()) ? nullptr : it->get();
}

void PluginManager::setEnabled(Plugin& plugin, bool isEnabled)
{
   if (isEnabled)
   {
      plugin.load();
   }
   else
   {
      plugin.unload();
   }
}

std::filesystem::path PluginManager::userFolder()
{
#if defined(_WIN32)
   const std::filesystem::path base = environmentPath("APPDATA");
#elif defined(__APPLE__)
   const std::filesystem::path home = environmentPath("HOME");
   const std::filesystem::path base = home.empty() ? home : (home / "Library" / "Application Support");
#else
   std::filesystem::path base = environmentPath("XDG_CONFIG_HOME");
   if (base.empty() && !environmentPath("HOME").empty())
   {
      base = environmentPath("HOME") / ".config";
   }
#endif
   return base.empty() ? base : (base / folderName / "plugins");
}

void PluginManager::loadFile(const std::filesystem::path& file)
{
   // The same plugin in two folders (the user's and the project's) loads once.
   if (std::ranges::any_of(_plugins, [&file](const auto& plugin) { return plugin->name() == file.stem().string(); }))
   {
      return;
   }
   std::unique_ptr<Plugin> plugin;
   if (hasFileKind(file, {scriptKind}))
   {
      plugin = std::make_unique<ScriptPlugin>(file, _host);
   }
   else
   {
      plugin = std::make_unique<NativePlugin>(file, _host);
   }
   if (!_disabledNames.contains(plugin->name()))
   {
      plugin->load();
   }
   _plugins.push_back(std::move(plugin));
}
