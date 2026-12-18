#include "plugins/native_plugin.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <memory>
#include <string>

#include "plugins/plugin_exporter.h"

namespace
{
void* openLibrary(const std::filesystem::path& file)
{
#if defined(_WIN32)
   return LoadLibraryW(file.wstring().c_str());
#else
   return dlopen(file.string().c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

void* findSymbol(void* library, const char* name)
{
#if defined(_WIN32)
   return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
#else
   return dlsym(library, name);
#endif
}

void closeLibrary(void* library)
{
#if defined(_WIN32)
   FreeLibrary(static_cast<HMODULE>(library));
#else
   dlclose(library);
#endif
}

std::string textOf(const char* text)
{
   return (text != nullptr) ? std::string(text) : std::string();
}
}  // namespace

// An export job as the add-on sees it: the job and the folder text it may ask for.
struct PluginExportJob
{
   ExportJob& job;
   std::string folder;
};

// The functions handed to the add-on. A null string or an unknown animation is reported, never
// followed.
struct NativeApi
{
   static NativePlugin& plugin(void* host)
   {
      return *static_cast<NativePlugin*>(host);
   }

   static void log(void* host, const char* message)
   {
      plugin(host).log(textOf(message));
   }

   static void addExporter(void* host, const PluginExportFormat* exporter)
   {
      NativePlugin& self = plugin(host);
      if (exporter == nullptr)
      {
         return;
      }
      PluginExporterSpec spec;
      spec.id = textOf(exporter->id);
      spec.label = exporter->label ? textOf(exporter->label) : spec.id;
      if (exporter->fileKind != nullptr)
      {
         spec.fileKinds.push_back(exporter->fileKind);
      }
      const PluginExportFormat callbacks = *exporter;
      if (callbacks.exportSkin != nullptr)
      {
         spec.exportSkin = [callbacks](ExportJob& job)
         {
            PluginExportJob handle{job, job.folder().string()};
            callbacks.exportSkin(callbacks.userData, &handle);
         };
      }
      if (callbacks.exportAnimation != nullptr)
      {
         spec.exportAnimation = [callbacks](ExportJob& job, const Animation& animation)
         {
            PluginExportJob handle{job, job.folder().string()};
            callbacks.exportAnimation(callbacks.userData, &handle, animation.name.c_str());
         };
      }
      const std::string id = spec.id;
      const std::string error = addPluginExporter(std::move(spec));
      if (!error.empty())
      {
         self.reportError(error);
         return;
      }
      self.rememberExporter(id);
   }

   static const Animation* animation(PluginExportJob* job, const char* name)
   {
      const Animation* found = findJobAnimation(job->job, textOf(name));
      if (found == nullptr)
      {
         job->job.addError("An add-on asked for an animation the export does not have: " + textOf(name));
      }
      return found;
   }

   static const char* jobFolder(PluginExportJob* job)
   {
      return job->folder.c_str();
   }

   static int jobSpriteCount(PluginExportJob* job, const char* name)
   {
      const Animation* found = animation(job, name);
      return (found != nullptr) ? static_cast<int>(job->job.sprites(*found).frames.size()) : 0;
   }

   static int jobSpriteDuration(PluginExportJob* job, const char* name, int sprite)
   {
      const Animation* found = animation(job, name);
      if (found == nullptr)
      {
         return 0;
      }
      const std::vector<int>& durations = job->job.sprites(*found).durationsMs;
      return ((sprite >= 0) && (sprite < static_cast<int>(durations.size()))) ? durations[static_cast<size_t>(sprite)] : 0;
   }

   static int jobWriteSprite(PluginExportJob* job, const char* name, int sprite, const char* relativePath)
   {
      const Animation* found = animation(job, name);
      return ((found != nullptr) && writeJobSprite(job->job, *found, sprite, textOf(relativePath))) ? 1 : 0;
   }

   static int jobWriteText(PluginExportJob* job, const char* relativePath, const char* text)
   {
      return writeJobText(job->job, textOf(relativePath), textOf(text)) ? 1 : 0;
   }

   static void jobError(PluginExportJob* job, const char* message)
   {
      job->job.addError(textOf(message));
   }
};

NativePlugin::NativePlugin(std::filesystem::path file) : Plugin(std::move(file))
{
}

NativePlugin::~NativePlugin()
{
   unload();
}

bool NativePlugin::isLibraryFile(const std::filesystem::path& file)
{
   const std::filesystem::path kind = file.extension();
#if defined(_WIN32)
   return kind == ".dll";
#elif defined(__APPLE__)
   return (kind == ".dylib") || (kind == ".so");
#else
   return kind == ".so";
#endif
}

bool NativePlugin::start()
{
   _library = openLibrary(file());
   if (_library == nullptr)
   {
      reportError("Cannot load the add-on " + file().filename().string());
      return false;
   }
   const auto version = reinterpret_cast<PluginApiVersionFunction>(findSymbol(_library, "plugin_api_version"));
   const auto load = reinterpret_cast<PluginLoadFunction>(findSymbol(_library, "plugin_load"));
   if ((version == nullptr) || (load == nullptr))
   {
      reportError("Not an add-on: plugin_api_version or plugin_load is missing");
      return false;
   }
   const uint32_t wanted = version();
   if (wanted != PLUGIN_API_VERSION)
   {
      reportError(
         "Made for plugin interface " + std::to_string(wanted) + ", this version speaks " + std::to_string(PLUGIN_API_VERSION) +
         ": ask its author for an update"
      );
      return false;
   }
   _api = PluginHostApi{
      .apiVersion = PLUGIN_API_VERSION,
      .host = this,
      .log = NativeApi::log,
      .addExporter = NativeApi::addExporter,
      .jobFolder = NativeApi::jobFolder,
      .jobSpriteCount = NativeApi::jobSpriteCount,
      .jobSpriteDuration = NativeApi::jobSpriteDuration,
      .jobWriteSprite = NativeApi::jobWriteSprite,
      .jobWriteText = NativeApi::jobWriteText,
      .jobError = NativeApi::jobError,
   };
   if (load(&_api) == 0)
   {
      reportError(error().empty() ? "The add-on refused to load" : error());
      return false;
   }
   return error().empty();
}

void NativePlugin::stop()
{
   if (_library != nullptr)
   {
      closeLibrary(_library);
      _library = nullptr;
   }
}
