#pragma once

#include "plugins/plugin.h"
#include "plugins/plugin_api.h"

// A compiled add-on: a shared library speaking the C interface of plugin_api.h. It is loaded
// only when it speaks the same interface version; it registers export formats.
class NativePlugin : public Plugin
{
public:
   explicit NativePlugin(std::filesystem::path file);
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

   void* _library = nullptr;
   PluginHostApi _api{};
};
