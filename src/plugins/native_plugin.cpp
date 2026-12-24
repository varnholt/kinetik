#include "plugins/native_plugin.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/project.h"
#include "plugins/plugin_edits.h"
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

std::optional<std::string> optionalTextOf(const char* text)
{
   return (text != nullptr) ? std::optional<std::string>(text) : std::nullopt;
}

// The strings of a null-ended list, like an importer's file kinds.
std::vector<std::string> textListOf(const char* const* list)
{
   std::vector<std::string> texts;
   for (; (list != nullptr) && (*list != nullptr); ++list)
   {
      texts.emplace_back(*list);
   }
   return texts;
}

std::filesystem::path pathOf(const char* text)
{
   return std::filesystem::path(reinterpret_cast<const char8_t*>(textOf(text).c_str()));
}
}  // namespace

// An export job as the add-on sees it: the job and the folder text it may ask for.
struct PluginExportJob
{
   ExportJob& job;
   std::string folder;
};

// The widgets of a drawing panel as the add-on sees them.
struct PluginPanelUi
{
   PanelUi& ui;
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

   // --- version 2: commands, importers and panels -------------------------------------------
   static void addCommand(void* host, const PluginCommandSpec* spec)
   {
      NativePlugin& self = plugin(host);
      if ((spec == nullptr) || (spec->name == nullptr) || (spec->run == nullptr))
      {
         self.reportError("addCommand needs a name and a run function");
         return;
      }
      PluginCommand command;
      command.name = spec->name;
      command.shortcut = textOf(spec->shortcut);
      command.menu = textOf(spec->menu);
      command.context = (spec->context != nullptr) ? std::string(spec->context) : std::string("everywhere");
      command.run = [run = spec->run, userData = spec->userData] { run(userData); };
      self.addCommand(std::move(command));
   }

   static void addImporter(void* host, const PluginImporterSpec* spec)
   {
      NativePlugin& self = plugin(host);
      const std::vector<std::string> fileKinds = (spec != nullptr) ? textListOf(spec->fileKinds) : std::vector<std::string>();
      if ((spec == nullptr) || (spec->name == nullptr) || fileKinds.empty() || (spec->import == nullptr))
      {
         self.reportError("addImporter needs a name, file kinds and an import function");
         return;
      }
      PluginImporter importer;
      importer.name = spec->name;
      importer.fileKinds = fileKinds;
      importer.import = [import = spec->import, userData = spec->userData](const std::vector<std::filesystem::path>& files)
      {
         std::vector<std::string> texts;
         for (const std::filesystem::path& file : files)
         {
            const std::u8string text = file.u8string();
            texts.emplace_back(text.begin(), text.end());
         }
         std::vector<const char*> pointers;
         for (const std::string& text : texts)
         {
            pointers.push_back(text.c_str());
         }
         import(userData, pointers.data(), static_cast<int>(pointers.size()));
      };
      self.addImporter(std::move(importer));
   }

   static void addPanel(void* host, const PluginPanelSpec* spec)
   {
      NativePlugin& self = plugin(host);
      if ((spec == nullptr) || (spec->title == nullptr) || (spec->draw == nullptr))
      {
         self.reportError("addPanel needs a title and a draw function");
         return;
      }
      PluginPanel panel;
      panel.title = spec->title;
      panel.draw = [draw = spec->draw, userData = spec->userData](PanelUi& ui)
      {
         PluginPanelUi handle{ui};
         draw(userData, &handle);
      };
      self.addPanel(std::move(panel));
   }

   static void uiLabel(PluginPanelUi* ui, const char* text)
   {
      ui->ui.label(textOf(text));
   }

   static int uiButton(PluginPanelUi* ui, const char* text)
   {
      return ui->ui.button(textOf(text)) ? 1 : 0;
   }

   static int uiSlider(PluginPanelUi* ui, const char* label, double* value, double min, double max)
   {
      return ((value != nullptr) && ui->ui.slider(textOf(label), *value, min, max)) ? 1 : 0;
   }

   static int uiCheckbox(PluginPanelUi* ui, const char* label, int* value)
   {
      if (value == nullptr)
      {
         return 0;
      }
      bool isChecked = *value != 0;
      const bool isChanged = ui->ui.checkbox(textOf(label), isChecked);
      *value = isChecked ? 1 : 0;
      return isChanged ? 1 : 0;
   }

   static int uiTextField(PluginPanelUi* ui, const char* label, char* text, int size)
   {
      if ((text == nullptr) || (size < 1))
      {
         return 0;
      }
      std::string edited(text);
      if (!ui->ui.textField(textOf(label), edited))
      {
         return 0;
      }
      const size_t length = std::min(edited.size(), static_cast<size_t>(size - 1));
      edited.copy(text, length);
      text[length] = '\0';
      return 1;
   }

   static void uiImage(PluginPanelUi* ui, const char* pngFile, double width)
   {
      ui->ui.image(pathOf(pngFile), width);
   }

   // --- version 2: the editor --------------------------------------------------------------------
   static void showStatus(void* host, const char* message)
   {
      NativePlugin& self = plugin(host);
      self.log(textOf(message));
      if (self._host != nullptr)
      {
         self._host->showStatus(textOf(message));
      }
   }

   static Project* openProject(NativePlugin& self)
   {
      return (self._host != nullptr) ? self._host->project() : nullptr;
   }

   static const char* projectJson(void* host)
   {
      NativePlugin& self = plugin(host);
      const Project* project = openProject(self);
      if (project == nullptr)
      {
         return nullptr;
      }
      self._projectText = pluginEdits::projectView(*project).dump();
      return self._projectText.c_str();
   }

   static const char* selectedAnimation(void* host)
   {
      NativePlugin& self = plugin(host);
      self._selectedAnimation = (self._host != nullptr) ? self._host->selectedAnimation() : std::string();
      return self._selectedAnimation.empty() ? nullptr : self._selectedAnimation.c_str();
   }

   // Logs and reports `error`; 0, for the add-on to see it failed.
   static int failed(NativePlugin& self, const std::string& error)
   {
      self.reportError(error);
      self.log("Error: " + error);
      return 0;
   }

   static int addParts(void* host, const char* const* pngFiles, int fileCount)
   {
      NativePlugin& self = plugin(host);
      if (openProject(self) == nullptr)
      {
         return failed(self, "addParts: no project is open");
      }
      std::vector<std::filesystem::path> files;
      for (int i = 0; (pngFiles != nullptr) && (i < fileCount); ++i)
      {
         files.push_back(pathOf(pngFiles[i]));
      }
      self._host->addParts(files);
      return 1;
   }

   static int edit(void* host, const char* label, void (*change)(void* userData), void* userData)
   {
      NativePlugin& self = plugin(host);
      if ((openProject(self) == nullptr) || (change == nullptr))
      {
         return failed(self, "edit: no project is open");
      }
      self._host->edit(
         textOf(label),
         [&]
         {
            ++self._editDepth;
            change(userData);
            --self._editDepth;
         }
      );
      return 1;
   }

   // Runs `change` on the open project inside edit; 0 and a logged error when it cannot.
   template <typename Change>
   static int changeProject(void* host, const char* what, const Change& change)
   {
      NativePlugin& self = plugin(host);
      Project* project = openProject(self);
      if ((project == nullptr) || (self._editDepth == 0))
      {
         return failed(self, std::string(what) + ": changes go inside edit, with a project open, so they can be undone");
      }
      try
      {
         change(*project);
      }
      catch (const std::exception& exception)
      {
         return failed(self, std::string(what) + ": " + exception.what());
      }
      return 1;
   }

   static int setRotate(void* host, const char* animation, const char* bone, int frame, double degrees)
   {
      return changeProject(
         host, "setRotate", [&](Project& project) { pluginEdits::keyRotate(project, textOf(animation), textOf(bone), frame, degrees); }
      );
   }

   static int setMove(void* host, const char* animation, const char* bone, int frame, double x, double y)
   {
      return changeProject(
         host, "setMove", [&](Project& project) { pluginEdits::keyMove(project, textOf(animation), textOf(bone), frame, x, y); }
      );
   }

   static int setScale(void* host, const char* animation, const char* bone, int frame, double x, double y)
   {
      return changeProject(
         host, "setScale", [&](Project& project) { pluginEdits::keyScale(project, textOf(animation), textOf(bone), frame, x, y); }
      );
   }

   static int setImage(void* host, const char* animation, const char* part, int frame, const char* image)
   {
      return changeProject(
         host,
         "setImage",
         [&](Project& project) { pluginEdits::keyImage(project, textOf(animation), textOf(part), frame, optionalTextOf(image)); }
      );
   }

   static int setColor(void* host, const char* animation, const char* part, int frame, double r, double g, double b, double a)
   {
      return changeProject(
         host,
         "setColor",
         [&](Project& project) { pluginEdits::keyColor(project, textOf(animation), textOf(part), frame, Color{r, g, b, a}); }
      );
   }

   static int
   setEvent(void* host, const char* animation, const char* event, int frame, int intValue, double floatValue, const char* stringValue)
   {
      const EventValue value{.intValue = intValue, .floatValue = floatValue, .stringValue = textOf(stringValue)};
      return changeProject(
         host, "setEvent", [&](Project& project) { pluginEdits::keyEvent(project, textOf(animation), textOf(event), frame, value); }
      );
   }

   static int addAnimation(void* host, const char* name, int frameCount)
   {
      return changeProject(host, "addAnimation", [&](Project& project) { pluginEdits::addAnimation(project, textOf(name), frameCount); });
   }

   static int addSkin(void* host, const char* name)
   {
      return changeProject(host, "addSkin", [&](Project& project) { pluginEdits::addSkin(project, textOf(name)); });
   }

   static int removeSkin(void* host, const char* name)
   {
      return changeProject(host, "removeSkin", [&](Project& project) { pluginEdits::removeSkin(project, textOf(name)); });
   }

   static int setSkinImage(void* host, const char* skin, const char* part, const char* image)
   {
      return changeProject(
         host,
         "setSkinImage",
         [&](Project& project) { pluginEdits::setSkinImage(project, textOf(skin), textOf(part), optionalTextOf(image), {}); }
      );
   }

   static int addEvent(void* host, const char* name, int intValue, double floatValue, const char* stringValue)
   {
      const EventValue defaults{.intValue = intValue, .floatValue = floatValue, .stringValue = textOf(stringValue)};
      return changeProject(host, "addEvent", [&](Project& project) { pluginEdits::addEvent(project, textOf(name), defaults); });
   }
};

NativePlugin::NativePlugin(std::filesystem::path file, PluginHost* host) : Plugin(std::move(file)), _host(host)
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
   if ((wanted < PLUGIN_API_OLDEST_VERSION) || (wanted > PLUGIN_API_VERSION))
   {
      reportError(
         "Made for plugin interface " + std::to_string(wanted) + ", this version speaks " + std::to_string(PLUGIN_API_OLDEST_VERSION) +
         " to " + std::to_string(PLUGIN_API_VERSION) + ": " +
         ((wanted > PLUGIN_API_VERSION) ? "update Kinetik" : "ask its author for an update")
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
      .addCommand = NativeApi::addCommand,
      .addImporter = NativeApi::addImporter,
      .addPanel = NativeApi::addPanel,
      .uiLabel = NativeApi::uiLabel,
      .uiButton = NativeApi::uiButton,
      .uiSlider = NativeApi::uiSlider,
      .uiCheckbox = NativeApi::uiCheckbox,
      .uiTextField = NativeApi::uiTextField,
      .uiImage = NativeApi::uiImage,
      .showStatus = NativeApi::showStatus,
      .projectJson = NativeApi::projectJson,
      .selectedAnimation = NativeApi::selectedAnimation,
      .addParts = NativeApi::addParts,
      .edit = NativeApi::edit,
      .setRotate = NativeApi::setRotate,
      .setMove = NativeApi::setMove,
      .setScale = NativeApi::setScale,
      .setImage = NativeApi::setImage,
      .setColor = NativeApi::setColor,
      .setEvent = NativeApi::setEvent,
      .addAnimation = NativeApi::addAnimation,
      .addSkin = NativeApi::addSkin,
      .removeSkin = NativeApi::removeSkin,
      .setSkinImage = NativeApi::setSkinImage,
      .addEvent = NativeApi::addEvent,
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
