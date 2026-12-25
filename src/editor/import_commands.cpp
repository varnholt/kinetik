#include <system_error>

#include <IconsFontAwesome6.h>

#include "core/layer_import.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/importers.h"
#include "editor/viewport_panel.h"
#include "io/layered_file.h"
#include "motion/video_reader.h"

namespace
{
constexpr const char* importLayersCommand = "Import layers from Photoshop or Aseprite...";
constexpr const char* updateFromLayersCommand = "Update parts from the layered file";
constexpr const char* addImagesCommand = "Add images as parts...";  // one of Rig mode's commands

std::filesystem::file_time_type modificationTime(const std::filesystem::path& path)
{
   std::error_code ignored;
   return std::filesystem::last_write_time(path, ignored);
}

std::filesystem::path projectFileFor(const std::filesystem::path& drawing)
{
   return drawing.parent_path() / (drawing.stem().string() + ".kinetik.json");
}

// "hero.json" for "hero.psd", unless that name is taken (Aseprite writes "hero.json" sprite
// sheet data next to "hero.aseprite"), which is never overwritten.
Project newProjectFor(const std::filesystem::path& drawing)
{
   const std::string stem = drawing.stem().string();
   std::string skeleton = stem + ".json";
   for (int number = 2; std::filesystem::exists(drawing.parent_path() / skeleton); ++number)
   {
      skeleton = stem + "_skeleton" + ((number > 2) ? std::to_string(number) : std::string()) + ".json";
   }
   return Project::create(projectFileFor(drawing), skeleton);
}

std::string countOf(int count, const char* thing)
{
   return std::to_string(count) + " " + thing + ((count == 1) ? "" : "s");
}

std::string describe(const LayerImportSummary& summary, const std::filesystem::path& file)
{
   const std::string name = file.filename().string();
   std::vector<std::string> changes;
   if (summary.added > 0)
   {
      changes.push_back(countOf(summary.added, "new part"));
   }
   if (summary.updated > 0)
   {
      changes.push_back(countOf(summary.updated, "part") + " updated");
   }
   if (summary.frames > 0)
   {
      changes.push_back(countOf(summary.frames, "frame image") + " to switch to with part keys");
   }
   if (changes.empty())
   {
      return "No layer of " + name + " changed";
   }
   std::string message = name + ": ";
   for (size_t i = 0; i < changes.size(); ++i)
   {
      message += ((i > 0) ? ", " : "") + changes[i];
   }
   return message;
}
}  // namespace

void Editor::registerImportCommands()
{
   addCommand(importLayersCommand, "", 0, [this] { chooseLayeredFileToImport(); }, [] { return true; });
   addCommand(
      updateFromLayersCommand,
      "",
      0,
      [this] { importLayeredFile(_project->resolve(_project->settings.layerSource.file)); },
      [this] { return hasProject() && !_project->settings.layerSource.file.empty(); }
   );
}

// The kinds of file the editor brings in. The File menu lists their commands in this order.
void Editor::registerImporters()
{
   _importers.add(
      {.name = "Images as parts",
       .fileKinds = partImageKinds(),
       .takesManyFiles = true,
       .import = [](Editor& editor, const std::vector<std::filesystem::path>& files)
       { editor.addParts(files, editor._viewportPanel->partDropPoint()); },
       .fileMenuCommand = addImagesCommand}
   );
   _importers.add(
      {.name = "Layers of a Photoshop or Aseprite file",
       .fileKinds = layeredFileKinds(),
       .import = [](Editor& editor, const std::vector<std::filesystem::path>& files) { editor.importLayeredFile(files.front()); },
       .fileMenuCommand = importLayersCommand,
       .startButton = ICON_FA_LAYER_GROUP "  Import layers from Photoshop or Aseprite...",
       .startTooltip = "Every layer becomes a part, in place, with a bone of its own to rig from"}
   );
   _importers.add(
      {.name = "Motion from a video",
       .fileKinds = videoFileKinds(),
       .needsProject = true,
       .import = [](Editor& editor, const std::vector<std::filesystem::path>& files) { editor.openMotionFromVideo(files.front()); }}
   );
   _importers.add(
      {.name = "Kinetik project or Spine skeleton",
       .fileKinds = {".json", ".skel"},
       .import = [](Editor& editor, const std::vector<std::filesystem::path>& files)
       { editor.closeProjectThen([&editor, file = files.front()] { editor.openProject(file); }); }}
   );
}

// Anything no importer reads is tried as a project, which explains what it could not read.
void Editor::openFile(const std::filesystem::path& path)
{
   if (const Importer* importer = _importers.forFile(path, hasProject()))
   {
      importer->import(*this, {path});
   }
   else
   {
      closeProjectThen([this, path] { openProject(path); });
   }
}

// Files dropped together go to the first importer that takes many files and reads some of them
// (PNGs and folders of them become parts); otherwise the first file opens on its own.
void Editor::openDroppedFiles(const std::vector<std::filesystem::path>& files)
{
   for (const Importer& importer : _importers.all())
   {
      if (!importer.takesManyFiles || (importer.needsProject && !hasProject()))
      {
         continue;
      }
      const std::vector<std::filesystem::path> matching = filesOfKinds(files, importer.fileKinds);
      if (!matching.empty())
      {
         importer.import(*this, matching);
         return;
      }
   }
   if (!files.empty())
   {
      openFile(files.front());
   }
}

void Editor::chooseLayeredFileToImport()
{
   if (!hasNativeFileDialog())
   {
      choosePathToOpen();
   }
   else
   {
      askForFileToOpen(FileChoice::LayeredDrawing, [this](const std::filesystem::path& file) { importLayeredFile(file); });
   }
}

void Editor::importLayeredFile(const std::filesystem::path& path)
{
   const auto drawing = loadLayeredFile(path);
   if (!drawing)
   {
      showError(drawing.error());
      return;
   }
   const bool isNewProject = ensureProjectFor(path);

   // Imported into a copy first, so an import that changes nothing leaves no undo step.
   Project imported = *_project;
   const std::string source = std::filesystem::proximate(path, _project->projectFile().parent_path()).generic_string();
   const LayerImportSummary summary = importLayers(imported, *drawing, source);
   if ((summary.added > 0) || (summary.updated > 0) || (summary.frames > 0))
   {
      _pendingPose.reset();
      edit("import layers", [this, &imported] { _project = std::move(imported); });
      _frameCache.clear();
   }
   if (isNewProject)
   {
      _history.clear();  // an empty project is nothing to go back to
   }
   rememberLayerSourceTime();
   showStatus(describe(summary, path) + (isNewProject ? " - save to keep the new project" : ""));
}

bool Editor::ensureProjectFor(const std::filesystem::path& drawing)
{
   const bool isNewProject = !hasProject() && !openProjectFor(drawing);
   if (isNewProject)
   {
      setProject(newProjectFor(drawing));
   }
   return isNewProject;
}

// The project of an earlier import of this drawing, if there is one next to it.
bool Editor::openProjectFor(const std::filesystem::path& drawing)
{
   const std::filesystem::path projectFile = projectFileFor(drawing);
   if (!std::filesystem::exists(projectFile))
   {
      return false;
   }
   openProject(projectFile);
   return hasProject();
}

void Editor::rememberLayerSourceTime()
{
   const std::string& file = _project->settings.layerSource.file;
   _layerSourceTime = file.empty() ? std::filesystem::file_time_type{} : modificationTime(_project->resolve(file));
}

// Saving the drawing in Photoshop or Aseprite updates the parts here, as one undoable step.
void Editor::updateFromChangedLayeredFile()
{
   const std::string& file = _project->settings.layerSource.file;
   if (file.empty())
   {
      return;
   }
   const std::filesystem::path path = _project->resolve(file);
   const auto time = modificationTime(path);
   if ((time == _layerSourceTime) || (time == std::filesystem::file_time_type{}))
   {
      return;
   }
   _layerSourceTime = time;
   importLayeredFile(path);
}
