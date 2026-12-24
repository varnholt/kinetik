#pragma once

#include <string>

#include "plugins/plugin.h"
#include "plugins/plugin_api.h"

// A compiled add-on: a shared library speaking the C interface of plugin_api.h. It is loaded
// only when it speaks an interface version this program offers; it registers export formats,
// commands, importers and panels, and may change the open project through the host.
class NativePlugin : public Plugin
{
public:
   // `host` is the editor, or null on the command line (then the add-on can only export).
   NativePlugin(std::filesystem::path file, PluginHost* host);
   ~NativePlugin() override;

   bool isScript() const override
   {
      return false;
   }

   // Whether `file` is a shared library on this system: ".dll", ".so", or on macOS also ".dylib".
   static bool isLibraryFile(const std::filesystem::path& file);

protected:
   bool start() override;
   void stop() override;

private:
   friend struct NativeApi;

   PluginHost* _host;
   void* _library = nullptr;
   PluginHostApi _api{};
   int _editDepth = 0;              // inside the host's edit, where the project may change
   std::string _projectText;        // what projectJson handed out last
   std::string _selectedAnimation;  // what selectedAnimation handed out last
};
