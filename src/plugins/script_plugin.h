#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "plugins/plugin.h"

struct lua_State;
class ExportJob;
struct Animation;

// A plugin written in Lua: one .lua file. It runs in a sandbox (no files, no programs, no native
// modules) and reaches the program only through the `app` table; see plugins/README.md.
class ScriptPlugin : public Plugin
{
public:
   ScriptPlugin(std::filesystem::path file, PluginHost* host);
   ~ScriptPlugin() override;

   bool isScript() const override
   {
      return true;
   }

protected:
   bool start() override;
   void stop() override;

private:
   friend struct ScriptApi;

   // Calls the function below its `argumentCount` arguments on the stack; on failure reports the
   // error and leaves no results.
   bool call(int argumentCount, int resultCount);
   // Calls the registered function `reference` with the arguments `pushArguments` pushes.
   bool callReference(int reference, const std::function<int()>& pushArguments);
   // Calls an exporter's function with the job, and the animation unless it is null.
   void runExport(ExportJob& job, int reference, const Animation* animation);

   PluginHost* _host;
   lua_State* _lua = nullptr;
   ExportJob* _job = nullptr;  // during an export call only
   PanelUi* _ui = nullptr;     // while a panel draws
   int _editDepth = 0;         // inside app.edit, where the document may change
   int _callDepth = 0;
   int64_t _instructionsLeft = 0;
};
