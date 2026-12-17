#include <system_error>

#include "core/layer_import.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "io/layered_file.h"
#include "motion/video_reader.h"

namespace
{
constexpr const char* importLayersCommand = "Import layers from Photoshop or Aseprite...";
constexpr const char* updateFromLayersCommand = "Update parts from the layered file";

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
   if ((summary.added == 0) && (summary.updated == 0))
   {
      return "No layer of " + name + " changed";
   }
   std::string message = name + ": ";
   if (summary.added > 0)
   {
      message += countOf(summary.added, "new part") + ((summary.updated > 0) ? ", " : "");
   }
   if (summary.updated > 0)
   {
      message += countOf(summary.updated, "part") + " updated";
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

void Editor::openFile(const std::filesystem::path& path)
{
   if (isLayeredFile(path))
   {
      importLayeredFile(path);
   }
   else if (isVideoFile(path) && hasProject())
   {
      openMotionFromVideo(path);
   }
   else
   {
      openProject(path);
   }
}

void Editor::chooseLayeredFileToImport()
{
   if (!hasNativeFileDialog())
   {
      choosePathToOpen();
   }
   else if (const auto file = askForFileToOpen(FileChoice::LayeredDrawing))
   {
      importLayeredFile(*file);
   }
}

void Editor::importLayeredFile(const std::filesystem::path& path)
{
   const auto drawing = loadLayeredFile(path);
   if (!drawing)
   {
      showStatus(drawing.error());
      return;
   }
   const bool isNewProject = !hasProject() && !openProjectFor(path);
   if (isNewProject)
   {
      setProject(newProjectFor(path));
   }

   // Imported into a copy first, so an import that changes nothing leaves no undo step.
   Project imported = *_project;
   const std::string source = std::filesystem::proximate(path, _project->projectFile().parent_path()).generic_string();
   const LayerImportSummary summary = importLayers(imported, *drawing, source);
   if ((summary.added > 0) || (summary.updated > 0))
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
