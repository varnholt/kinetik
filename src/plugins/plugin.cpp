#include "plugins/plugin.h"

#include "exporters/exporter_registry.h"

namespace
{
// Older messages fall away, so a plugin logging every frame cannot fill the memory.
constexpr size_t maxMessages = 100;
}  // namespace

bool Plugin::load()
{
   unload();
   _error.clear();
   _messages.clear();
   _isLoaded = start();
   if (!_isLoaded)
   {
      unload();
   }
   return _isLoaded;
}

void Plugin::unload()
{
   // What the plugin registered goes first: it may call into the plugin.
   for (const std::string& id : _exporterIds)
   {
      removeExporter(id);
   }
   _exporterIds.clear();
   _commands.clear();
   _importers.clear();
   _panels.clear();
   stop();
   _isLoaded = false;
}

void Plugin::log(const std::string& message)
{
   if (_messages.size() >= maxMessages)
   {
      _messages.erase(_messages.begin());
   }
   _messages.push_back(message);
}

void Plugin::reportError(const std::string& error)
{
   _error = error;
   ++_errorCount;
}

void Plugin::addCommand(PluginCommand command)
{
   _commands.push_back(std::move(command));
}

void Plugin::addImporter(PluginImporter importer)
{
   _importers.push_back(std::move(importer));
}

void Plugin::addPanel(PluginPanel panel)
{
   _panels.push_back(std::move(panel));
}

void Plugin::rememberExporter(const std::string& id)
{
   _exporterIds.push_back(id);
}
