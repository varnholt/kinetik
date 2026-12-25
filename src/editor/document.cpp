#include <algorithm>
#include <filesystem>
#include <fstream>

#include "editor/act_out_panel.h"
#include "editor/editor.h"
#include "editor/example_gallery.h"
#include "editor/export_dialog.h"
#include "editor/export_task.h"
#include "editor/pixel_panel.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"

// The open project: opening, saving, exporting, the recent files, undo and redo, and the files
// it watches on disk.

namespace
{
constexpr const char* recentFilesName = "kinetik_recent.txt";
constexpr size_t maxRecentFiles = 8;
constexpr std::chrono::seconds fileWatchInterval{1};

void saveRecentFiles(const std::vector<std::string>& files, const std::filesystem::path& folder)
{
   std::ofstream out(folder / recentFilesName);
   for (const auto& f : files)
   {
      out << f << '\n';
   }
}
}  // namespace

std::vector<std::string> Editor::loadRecentFiles() const
{
   std::vector<std::string> files;
   std::ifstream in(_settingsFolder / recentFilesName);
   for (std::string line; std::getline(in, line);)
   {
      // A file that is gone, like one in a browser page's memory before a reload, is not offered.
      std::error_code error;
      if (!line.empty() && std::filesystem::exists(line, error))
      {
         files.push_back(line);
      }
   }
   return files;
}

void Editor::saveUserSettings() const
{
   ::saveUserSettings(_userSettings, _settingsFolder);
}

void Editor::setAppearance(const Appearance& appearance)
{
   Appearance kept = appearance;
   kept.textSize = clampTextSize(appearance.textSize);
   if (kept == _userSettings.appearance)
   {
      return;
   }
   _userSettings.appearance = kept;
   saveUserSettings();
}

void Editor::openProject(const std::filesystem::path& path)
{
   auto opened = Project::open(path);
   if (!opened)
   {
      showError(opened.error());
      return;
   }
   setProject(std::move(*opened));

   const std::string file = _project->projectFile().string();
   rememberRecentFile(file);
   showStatus("Opened " + file);
}

const std::vector<Example>& Editor::examples() const
{
   return _exampleGallery->examples();
}

void Editor::openExample(const Example& example)
{
   auto opened = Project::open(example.projectFile);
   if (!opened)
   {
      showError(opened.error());
      return;
   }
   setProject(std::move(*opened));
   _openExample = example;
   showStatus("Opened the example " + exampleTitle(example) + ": saving asks where to keep your copy");
}

bool Editor::needsSaveLocation() const
{
   return _isUntitled || _openExample.has_value();
}

void Editor::saveExampleCopy(const std::filesystem::path& chosen)
{
   // A name picked in a save dialog may come with an extension; the copy is a folder.
   const std::filesystem::path folder = chosen.parent_path() / chosen.stem();
   const auto copied = copyExample(*_openExample, folder);
   if (!copied)
   {
      showError(copied.error());
      return;
   }
   _project->relocate(*copied);
   _openExample.reset();
   saveProject();
   rememberRecentFile(_project->projectFile().string());
   if (!hasUnsavedChanges())
   {
      showStatus("Saved a copy of the example in " + folder.string());
   }
}

void Editor::setProject(Project project)
{
   _project = std::move(project);
   _history.clear();
   _settingsBeforeWidgets.reset();
   _pendingPose.reset();
   _isPlaying = false;
   _selectedBone = -1;
   _selectedPart = -1;
   _isRigMode = false;
   _isUntitled = false;
   _openExample.reset();
   _shownSkinName = _project->settings.shownSkin.empty() ? std::string(defaultSkinName) : _project->settings.shownSkin;
   _revision = _savedRevision = _revision + 1;
   ++_renderRevision;
   _frameCache.clear();
   selectAnimation(_project->spine.animations.empty() ? -1 : 0);
   reloadReference();
   rememberLayerSourceTime();
   _wasPixelArtChosen = makesPixelArt(_project->settings.exports);
   _pixelPanel->setOpen(_wasPixelArtChosen);
}

void Editor::followPixelOutput()
{
   if (!hasProject())
   {
      return;
   }
   const bool isPixelArtChosen = makesPixelArt(_project->settings.exports);
   if (isPixelArtChosen && !_wasPixelArtChosen)
   {
      _pixelPanel->setOpen(true);
   }
   _wasPixelArtChosen = isPixelArtChosen;
}

void Editor::rememberRecentFile(const std::string& file)
{
   std::erase(_recentFiles, file);
   _recentFiles.insert(_recentFiles.begin(), file);
   if (_recentFiles.size() > maxRecentFiles)
   {
      _recentFiles.resize(maxRecentFiles);
   }
   saveRecentFiles(_recentFiles, _settingsFolder);
}

void Editor::clearRecentFiles()
{
   _recentFiles.clear();
   saveRecentFiles(_recentFiles, _settingsFolder);
}

void Editor::saveProject()
{
   if (!hasProject())
   {
      return;
   }
   if (needsSaveLocation())
   {
      chooseCharacterLocation();
      return;
   }
   if (writeProject())
   {
      showStatus("Saved " + _project->skeletonFile().string() + " and " + _project->projectFile().filename().string());
   }
}

void Editor::saveQuietly()
{
   if (!hasProject())
   {
      return;
   }
   if (needsSaveLocation())
   {
      chooseCharacterLocation();
      return;
   }
   writeProject();
}

bool Editor::writeProject()
{
   _project->storeTimings();
   if (!_project->save())
   {
      const std::string& reason = _project->saveError();
      showError(reason.empty() ? std::string("Saving failed: check that the files are writable") : ("Saving failed: " + reason));
      return false;
   }
   _savedRevision = _revision;
   return true;
}

void Editor::exportAll()
{
   if (!hasProject())
   {
      return;
   }
   std::set<std::string> all;
   for (const Animation& animation : _project->spine.animations)
   {
      all.insert(animation.name);
   }
   exportOnly(all);
}

void Editor::exportOnly(const std::set<std::string>& animationNames)
{
   if (!hasProject() || isExporting())
   {
      return;
   }
   if (_openExample)
   {
      // The exports would go into the example's folder; they belong next to the artist's copy.
      chooseCharacterLocation();
      showStatus("Save your copy of the example first, then export it");
      return;
   }
   const std::vector<const Exporter*> chosen = chosenExporters(_project->settings.exports);
   if (std::ranges::all_of(chosen, [](const Exporter* exporter) { return exporter->runsOnAnyThread(); }))
   {
      _exportTask->start(*_project, animationNames, skinsToExport(*_project, shownSkin()), chosen);
      showStatus("Exporting...");
      return;
   }
   std::vector<const Animation*> animations;
   for (const Animation& animation : _project->spine.animations)
   {
      if (animationNames.contains(animation.name))
      {
         animations.push_back(&animation);
      }
   }
   finishExport(exportAnimations(*_project, animations, skinsToExport(*_project, shownSkin())), false);
}

bool Editor::isExporting() const
{
   return _exportTask->isRunning();
}

void Editor::cancelExport()
{
   _exportTask->cancel();
}

void Editor::updateExport()
{
   if (auto report = _exportTask->takeReport())
   {
      finishExport(*report, _exportTask->isCancelled());
   }
}

void Editor::finishExport(const ExportReport& report, bool isCancelled)
{
   _exportDialog->setLastReport(report);
   if (isCancelled)
   {
      showStatus("Export cancelled after " + std::to_string(report.written.size()) + " files");
   }
   else if (report.errors.empty())
   {
      showStatus(
         "Exported " + std::to_string(report.written.size()) + " files to " + _project->resolve(_project->settings.exports.folder).string()
      );
   }
   else
   {
      showError(report.errors.front());
   }
}

std::string Editor::windowTitle() const
{
   if (!_project)
   {
      return "Kinetik";
   }
   const std::string example = _openExample ? " (example)" : "";
   return std::string(hasUnsavedChanges() ? "* " : "") + _project->projectFile().filename().string() + example + " - Kinetik";
}

void Editor::reloadReference()
{
   const ReferenceSettings& r = _project->settings.reference;
   if (r.sheet.empty() || !_reference.load(_project->resolve(r.sheet), _project->resolve(r.animations)))
   {
      _reference = {};
   }
}

const ReferenceAnimation* Editor::referenceAnimation()
{
   if (!hasProject() || !_reference.isLoaded())
   {
      return nullptr;
   }
   return _reference.animation(_project->settings.reference.animation);
}

Texture* Editor::referenceTexture(int* index)
{
   const ReferenceAnimation* reference = referenceAnimation();
   if ((reference == nullptr) || reference->frames.empty())
   {
      return nullptr;
   }
   if (_referenceTexturesOf != reference->name)
   {
      _referenceTextures.clear();
      _referenceTexturesOf = reference->name;
   }
   const int i = _frame % static_cast<int>(reference->frames.size());
   if (index != nullptr)
   {
      *index = i;
   }
   auto [it, inserted] = _referenceTextures.try_emplace(i, Texture::Filter::Pixelated);
   if (inserted)
   {
      it->second.upload(reference->frames[i]);
   }
   return &it->second;
}

DocumentSnapshot Editor::snapshot(const std::string& label) const
{
   return {
      _project->spine.rig,
      _project->spine.animations,
      _project->poses,
      _project->mixSetups,
      _project->images(),
      _project->settings.layerSource,
      settingsSnapshot(),
      label
   };
}

SettingsSnapshot Editor::settingsSnapshot() const
{
   const ProjectSettings& settings = _project->settings;
   return {settings.pixel, settings.exports, settings.reference};
}

// Puts the settings back, and loads again what depends on a changed file name.
void Editor::restoreSettings(SettingsSnapshot settings)
{
   ProjectSettings& current = _project->settings;
   const bool isNewPalette = (settings.pixel.palette != current.pixel.palette);
   const bool isNewReference =
      (settings.reference.sheet != current.reference.sheet) || (settings.reference.animations != current.reference.animations);
   current.pixel = std::move(settings.pixel);
   current.exports = std::move(settings.exports);
   current.reference = std::move(settings.reference);
   if (isNewPalette)
   {
      _project->loadPalette();
   }
   if (isNewReference)
   {
      reloadReference();
   }
}

void Editor::restoreSnapshot(DocumentSnapshot s)
{
   _project->spine.rig = std::move(s.rig);
   _project->spine.animations = std::move(s.animations);
   _project->poses = std::move(s.poses);
   _project->mixSetups = std::move(s.mixSetups);
   _project->restoreImages(std::move(s.images));
   _project->settings.layerSource = std::move(s.layerSource);
   restoreSettings(std::move(s.settings));
   _frameCache.clear();
   if (_animationIndex >= static_cast<int>(_project->spine.animations.size()))
   {
      _animationIndex = static_cast<int>(_project->spine.animations.size()) - 1;
   }
   _pendingPose.reset();
   documentChanged();
}

void Editor::beginEdit(const std::string& label)
{
   if (!_isEditingAsOne)
   {
      _history.push(snapshot(label));
   }
}

void Editor::editAsOne(const std::string& label, const std::function<void()>& change)
{
   if (!hasProject() || _isEditingAsOne)
   {
      change();
      return;
   }
   beginEdit(label);
   // Ends the grouping however `change` ends, also when it throws.
   struct EditingAsOne
   {
      bool& isOn;
      ~EditingAsOne()
      {
         isOn = false;
      }
   };
   _isEditingAsOne = true;
   const EditingAsOne grouping{_isEditingAsOne};
   change();
}

void Editor::edit(const std::string& label, const std::function<void()>& change)
{
   if (!hasProject())
   {
      return;
   }
   beginEdit(label);
   change();
   documentChanged();
}

void Editor::editMixes(const std::string& label, const std::function<void()>& change)
{
   if (!hasProject())
   {
      return;
   }
   beginEdit(label);
   change();
   markUnsaved();
}

void Editor::markUnsaved()
{
   ++_revision;
}

void Editor::editSettings(const std::string& label, const std::function<void()>& change)
{
   if (!hasProject())
   {
      return;
   }
   const SettingsSnapshot before = settingsSnapshot();
   beginEdit(label);
   change();
   settingsChanged(before);
}

void Editor::settingsChanged(const SettingsSnapshot& before)
{
   if (settingsSnapshot().pixel != before.pixel)
   {
      documentChanged();  // the sprites look different
      return;
   }
   markUnsaved();
}

void Editor::beginSettingsWidgets()
{
   if (hasProject() && !_settingsBeforeWidgets)
   {
      _settingsBeforeWidgets = settingsSnapshot();
   }
}

void Editor::endSettingsWidgets(const std::string& label)
{
   if (!hasProject() || !_settingsBeforeWidgets || ImGui::IsAnyItemActive())
   {
      return;
   }
   const SettingsSnapshot before = std::move(*_settingsBeforeWidgets);
   _settingsBeforeWidgets.reset();
   const SettingsSnapshot after = settingsSnapshot();
   if (after == before)
   {
      return;
   }
   if (!_isEditingAsOne)
   {
      DocumentSnapshot step = snapshot(label);
      step.settings = before;
      _history.push(std::move(step));
   }
   settingsChanged(before);
}

void Editor::documentChanged()
{
   markUnsaved();
   ++_renderRevision;
   _project->loadMissingImages();
   invalidateRenders();
}

void Editor::undo()
{
   if (_actOutPanel->isActive())  // the pass in progress becomes its own undo step when it ends
   {
      return;
   }
   if (auto previous = _history.undo(snapshot("")))
   {
      showStatus("Undo " + previous->label);
      restoreSnapshot(std::move(*previous));
   }
}

void Editor::redo()
{
   if (auto next = _history.redo(snapshot("")))
   {
      showStatus("Redo " + next->label);
      restoreSnapshot(std::move(*next));
   }
}

void Editor::watchFiles()
{
   if (!hasProject() || ((std::chrono::steady_clock::now() - _lastWatch) < fileWatchInterval))
   {
      return;
   }
   _lastWatch = std::chrono::steady_clock::now();
   if (_project->reloadChangedFiles())
   {
      _frameCache.clear();
      invalidateRenders();
      showStatus("Part images changed on disk and were reloaded");
   }
   updateFromChangedLayeredFile();
}
