#include "editor/editor.h"

#include <imgui_internal.h>

#include <cmath>
#include <filesystem>
#include <fstream>

#include <IconsFontAwesome6.h>

#include "core/cycle_tools.h"
#include "editor/animations_panel.h"
#include "editor/command_palette.h"
#include "editor/curve_panel.h"
#include "editor/event_popup.h"
#include "editor/export_dialog.h"
#include "editor/file_dialog.h"
#include "editor/main_toolbar.h"
#include "editor/motion_from_video_dialog.h"
#include "editor/new_cycle_dialog.h"
#include "editor/pixel_panel.h"
#include "editor/pose_library_panel.h"
#include "editor/preview_panel.h"
#include "editor/properties_panel.h"
#include "editor/rig_panel.h"
#include "editor/skins_panel.h"
#include "editor/theme.h"
#include "editor/timeline_panel.h"
#include "editor/viewport_panel.h"
#include "editor/widgets.h"
#include "exporters/export_all.h"
#include "pixel/frame_renderer.h"

namespace
{
constexpr const char* recentFilesName = "kinetik_recent.txt";
// Written before the rename to Kinetik; read once so the recent list survives.
constexpr const char* legacyRecentFilesName = "pixelpuppet_recent.txt";
constexpr size_t maxRecentFiles = 8;
constexpr double frameCacheBudgetMs = 10.0;
constexpr double statusSeconds = 6.0;
constexpr double statusFadeSeconds = 1.0;
constexpr double fileWatchSeconds = 1.0;
// Hold the last pose of a once-only animation this long before the editor plays it again.
constexpr double repeatPauseMilliseconds = 500.0;
constexpr float welcomeWidth = 460.0f;
constexpr float welcomeMargin = 40.0f;
constexpr float welcomeHeightWithoutRecent = 300.0f;
constexpr float welcomeOpenButtonHeight = 1.4f;  // in frame heights
constexpr float welcomeTopShare = 0.4f;          // share of the free height above the content
constexpr float recentFolderGap = 24.0f;         // between a recent file's name and its folder
constexpr float recentFolderMargin = 6.0f;

const char* toolName(PoseTool tool)
{
   switch (tool)
   {
      case PoseTool::Pose:
         return "Pose tool";
      case PoseTool::Move:
         return "Move tool";
      case PoseTool::Chain:
         return "Chain tool";
   }
   return "";
}

std::vector<std::string> loadRecentFiles()
{
   std::vector<std::string> files;
   const bool useLegacy = !std::filesystem::exists(recentFilesName) && std::filesystem::exists(legacyRecentFilesName);
   std::ifstream in(useLegacy ? legacyRecentFilesName : recentFilesName);
   for (std::string line; std::getline(in, line);)
   {
      if (!line.empty())
      {
         files.push_back(line);
      }
   }
   return files;
}

void saveRecentFiles(const std::vector<std::string>& files)
{
   std::ofstream out(recentFilesName);
   for (const auto& f : files)
   {
      out << f << '\n';
   }
}

double millisecondsSince(std::chrono::steady_clock::time_point start)
{
   return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

Editor::Editor()
    : _currentFrame(std::make_unique<RenderedFrame>()),
      _toolbar(std::make_unique<MainToolbar>()),
      _animationsPanel(std::make_unique<AnimationsPanel>()),
      _viewportPanel(std::make_unique<ViewportPanel>()),
      _timelinePanel(std::make_unique<TimelinePanel>()),
      _curvePanel(std::make_unique<CurvePanel>()),
      _pixelPanel(std::make_unique<PixelPanel>()),
      _propertiesPanel(std::make_unique<PropertiesPanel>()),
      _poseLibraryPanel(std::make_unique<PoseLibraryPanel>()),
      _skinsPanel(std::make_unique<SkinsPanel>()),
      _previewPanel(std::make_unique<PreviewPanel>()),
      _exportDialog(std::make_unique<ExportDialog>()),
      _commandPalette(std::make_unique<CommandPalette>()),
      _newCycleDialog(std::make_unique<NewCycleDialog>()),
      _eventPopup(std::make_unique<EventPopup>()),
      _motionFromVideoDialog(std::make_unique<MotionFromVideoDialog>()),
      _rigPanel(std::make_unique<RigPanel>())
{
   _recentFiles = loadRecentFiles();
   registerCommands();
   registerImporters();
}

Editor::~Editor() = default;

// --- project -------------------------------------------------------------------------------

void Editor::openProject(const std::filesystem::path& path)
{
   auto opened = Project::open(path);
   if (!opened)
   {
      showStatus(opened.error());
      return;
   }
   setProject(std::move(*opened));

   const std::string file = _project->projectFile().string();
   rememberRecentFile(file);
   showStatus("Opened " + file);
}

void Editor::setProject(Project project)
{
   _project = std::move(project);
   _history.clear();
   _pendingPose.reset();
   _isPlaying = false;
   _selectedBone = -1;
   _selectedPart = -1;
   _isRigMode = false;
   _isUntitled = false;
   _shownSkinName = defaultSkinName;
   _revision = _savedRevision = _revision + 1;
   ++_renderRevision;
   _frameCache.clear();
   selectAnimation(_project->spine.animations.empty() ? -1 : 0);
   reloadReference();
   rememberLayerSourceTime();
}

void Editor::rememberRecentFile(const std::string& file)
{
   std::erase(_recentFiles, file);
   _recentFiles.insert(_recentFiles.begin(), file);
   if (_recentFiles.size() > maxRecentFiles)
   {
      _recentFiles.resize(maxRecentFiles);
   }
   saveRecentFiles(_recentFiles);
}

void Editor::saveProject()
{
   if (!hasProject())
   {
      return;
   }
   if (_isUntitled)
   {
      chooseCharacterLocation();
      return;
   }
   _project->storeTimings();
   if (_project->save())
   {
      _savedRevision = _revision;
      showStatus("Saved " + _project->skeletonFile().string() + " and " + _project->projectFile().filename().string());
   }
   else
   {
      showStatus("Saving failed: check that the files are writable");
   }
}

void Editor::exportAll()
{
   if (!hasProject())
   {
      return;
   }
   std::vector<const Animation*> all;
   for (const Animation& a : _project->spine.animations)
   {
      all.push_back(&a);
   }
   const ExportReport report = exportAnimations(*_project, all, skinsToExport(*_project, shownSkin()));
   _exportDialog->setLastReport(report);
   if (report.errors.empty())
   {
      showStatus(
         "Exported " + std::to_string(report.written.size()) + " files to " + _project->resolve(_project->settings.exports.folder).string()
      );
   }
   else
   {
      showStatus(report.errors.front());
   }
}

std::string Editor::windowTitle() const
{
   if (!_project)
   {
      return "Kinetik";
   }
   const bool dirty = _revision != _savedRevision;
   return std::string(dirty ? "* " : "") + _project->projectFile().filename().string() + " - Kinetik";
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

// --- selection -----------------------------------------------------------------------------

Animation* Editor::animation()
{
   if (!_project || (_animationIndex < 0) || (_animationIndex >= static_cast<int>(_project->spine.animations.size())))
   {
      return nullptr;
   }
   return &_project->spine.animations[_animationIndex];
}

void Editor::selectAnimation(int index)
{
   if (index >= 0)
   {
      _isRigMode = false;
   }
   _animationIndex = index;
   _pendingPose.reset();
   _isPlaying = false;
   _frame = 0;
   invalidateRenders();
}

CellLayout Editor::cell()
{
   return _project->cellOf(animation());
}

void Editor::setFrame(int frame)
{
   const Animation* a = animation();
   const int last = (a != nullptr) ? a->frameCount : 0;
   frame = std::clamp(frame, 0, last);
   if (frame == _frame)
   {
      return;
   }
   if (_pendingPose)
   {
      _pendingPose.reset();
      showStatus("Unkeyed changes were dropped (press K to key them, or turn on auto key)");
   }
   _frame = frame;
   invalidateRenders();
}

void Editor::stepFrame(int delta)
{
   const Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   const int count = std::max(1, a->frameCount);
   setFrame(wrapFrame(_frame + delta, count));
}

void Editor::selectBone(int bone)
{
   _selectedBone = bone;
   // A bone's own part carries its name.
   const int part = ((bone >= 0) && hasProject()) ? rig().findSlot(rig().bones[bone].name) : -1;
   _selectedPart = ((part >= 0) && (rig().slots[part].bone == bone)) ? part : -1;
}

const Pose& Editor::pose()
{
   if (_pendingPose)
   {
      return *_pendingPose;
   }
   if (!_isShownPoseValid)
   {
      const Animation* a = animation();
      _shownPose = (a != nullptr) ? samplePose(rig(), *a, _frame) : setupPose(rig());
      _isShownPoseValid = true;
   }
   return _shownPose;
}

// --- editing -------------------------------------------------------------------------------

DocumentSnapshot Editor::snapshot(const std::string& label) const
{
   return {
      _project->spine.rig,
      _project->spine.animations,
      _project->poses,
      _project->mixSetups,
      _project->images(),
      _project->settings.layerSource,
      label
   };
}

void Editor::restoreSnapshot(DocumentSnapshot s)
{
   _project->spine.rig = std::move(s.rig);
   _project->spine.animations = std::move(s.animations);
   _project->poses = std::move(s.poses);
   _project->mixSetups = std::move(s.mixSetups);
   _project->restoreImages(std::move(s.images));
   _project->settings.layerSource = std::move(s.layerSource);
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
   _history.push(snapshot(label));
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

void Editor::documentChanged()
{
   markUnsaved();
   ++_renderRevision;
   _project->loadMissingImages();
   invalidateRenders();
}

int Editor::shownSkin() const
{
   return _project->spine.rig.findSkin(_shownSkinName).value_or(defaultSkin);
}

void Editor::showSkin(int skin)
{
   _shownSkinName = rig().skinName(skin);
   _frameCache.clear();
   invalidateRenders();
}

void Editor::invalidateRenders()
{
   _isShownPoseValid = false;
   _isCurrentFrameValid = false;
}

void Editor::undo()
{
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

void Editor::applyPose(const Pose& newPose, const std::vector<int>& changedBones)
{
   Animation* a = animation();
   if (a == nullptr)
   {
      for (int bone : changedBones)
      {
         BoneData& b = _project->spine.rig.bones[bone];
         b.position = newPose.bones[bone].position;
         b.rotation = newPose.bones[bone].rotation;
         b.scale = newPose.bones[bone].scale;
      }
      documentChanged();
      return;
   }
   if (!isAutoKeyOn)
   {
      _pendingPose = newPose;
      _isCurrentFrameValid = false;
      return;
   }
   for (int bone : changedBones)
   {
      keyBone(rig(), *a, _frame, bone, newPose.bones[bone]);
   }
   documentChanged();
}

void Editor::setAttachment(int slot, const AttachmentName& name)
{
   Animation* a = animation();
   edit(
      "change attachment",
      [&]
      {
         if (a == nullptr)
         {
            _project->spine.rig.slots[slot].setupAttachment = name;
            return;
         }
         setKey(a->attachments[slot], _frame, name);
         for (auto& k : a->attachments[slot])
         {
            k.curve.type = CurveType::Stepped;
         }
      }
   );
}

void Editor::setIkValue(int constraint, const IkValue& value)
{
   Animation* a = animation();
   if ((a != nullptr) && !isAutoKeyOn)
   {
      Pose changed = pose();
      changed.ik[constraint] = value;
      _pendingPose = std::move(changed);
      _isCurrentFrameValid = false;
      return;
   }
   edit(
      "change IK",
      [&]
      {
         if (a == nullptr)
         {
            _project->spine.rig.ikConstraints[constraint].setup = value;
            return;
         }
         setKey(a->ik[constraint], _frame, value);
      }
   );
}

void Editor::setIkUniform(int constraint, bool isUniform)
{
   edit("change IK", [&] { _project->spine.rig.ikConstraints[constraint].uniform = isUniform; });
}

int Editor::selectedIkConstraint() const
{
   return hasProject() ? _project->spine.rig.ikConstraintFor(_selectedBone) : -1;
}

bool Editor::canFlipSelectedBend() const
{
   const int constraint = selectedIkConstraint();
   return (constraint >= 0) && _project->spine.rig.ikConstraints[constraint].hasBend();
}

void Editor::flipSelectedBend()
{
   if (!canFlipSelectedBend())
   {
      return;
   }
   const int constraint = selectedIkConstraint();
   IkValue value = pose().ik[constraint];
   value.bendPositive = !value.bendPositive;
   setIkValue(constraint, value);
}

void Editor::renameAnimation(int index, const std::string& name)
{
   if (name.empty() || (_project->spine.animations[index].name == name))
   {
      return;
   }
   edit("rename animation", [&] { _project->spine.animations[index].name = name; });
}

void Editor::deleteAnimation(int index)
{
   const std::string name = _project->spine.animations[index].name;
   edit(
      "delete animation",
      [&]
      {
         _project->spine.animations.erase(_project->spine.animations.begin() + index);
         forgetAnimation(_project->mixSetups, index);
      }
   );
   selectAnimation(std::min(index, static_cast<int>(_project->spine.animations.size()) - 1));
   showStatus("Deleted " + name + " (Ctrl+Z brings it back)");
}

void Editor::keyCurrentPose()
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   const Pose shown = pose();
   edit(
      "key pose",
      [&]
      {
         keyPose(rig(), *a, _frame, shown, KeyScope::Everything);
         _pendingPose.reset();
      }
   );
   showStatus("Keyed the full pose at frame " + std::to_string(_frame));
}

// --- playback ------------------------------------------------------------------------------

void Editor::togglePlay()
{
   if (animation() == nullptr)
   {
      return;
   }
   _isPlaying = !_isPlaying;
   _playAccumulatorMs = 0;
   _lastTick = std::chrono::steady_clock::now();
   const auto order = animation()->playbackFrames();
   const auto it = std::ranges::find(order, _frame);
   _playIndex = (it == order.end()) ? 0 : static_cast<size_t>(it - order.begin());
}

void Editor::advancePlayback()
{
   const auto now = std::chrono::steady_clock::now();
   const double elapsed = std::chrono::duration<double, std::milli>(now - _lastTick).count();
   _lastTick = now;
   Animation* a = animation();
   if (!_isPlaying || (a == nullptr))
   {
      return;
   }
   _playAccumulatorMs += elapsed * view.playbackSpeed;
   const double frameMs = std::max(1.0, a->frameMilliseconds);
   const auto order = a->playbackFrames();
   bool moved = false;
   while (_playAccumulatorMs >= frameMs)
   {
      _playAccumulatorMs -= frameMs;
      ++_playIndex;
      if (_playIndex >= order.size())
      {
         if (a->loopMode == LoopMode::Once)
         {
            _playIndex = order.size() - 1;
            if (!view.repeatPlayback)
            {
               _isPlaying = false;
               break;
            }
            // Hold the last pose for a moment so the end reads, then start over.
            if (_endPauseMs <= 0)
            {
               _endPauseMs = repeatPauseMilliseconds;
            }
            _endPauseMs -= frameMs;
            if (_endPauseMs > 0)
            {
               continue;
            }
         }
         _playIndex = 0;
         _endPauseMs = 0;
      }
      moved = true;
   }
   if (moved)
   {
      _pendingPose.reset();
      _frame = order[_playIndex];
      invalidateRenders();
   }
}

// --- rendering -----------------------------------------------------------------------------

RenderedFrame& Editor::currentFrame()
{
   if (!_isCurrentFrameValid && hasProject())
   {
      renderInto(*_currentFrame, pose());
      _isCurrentFrameValid = true;
   }
   return *_currentFrame;
}

void Editor::renderInto(RenderedFrame& rendered, const Pose& shownPose)
{
   rendered.large = renderLarge(*_project, shownPose, cell(), shownSkin());
   rendered.sprite = shrinkLargeToSprite(*_project, rendered.large);
   rendered.largeTexture.upload(rendered.large);
   rendered.spriteTexture.upload(rendered.sprite);
}

void Editor::dropStaleFrameCache()
{
   if ((_frameCacheRevision != _renderRevision) || (_frameCacheAnimation != _animationIndex))
   {
      _frameCache.clear();
      _frameCacheRevision = _renderRevision;
      _frameCacheAnimation = _animationIndex;
   }
}

RenderedFrame* Editor::cachedFrame(int frame)
{
   dropStaleFrameCache();
   const auto it = _frameCache.find(frame);
   return (it == _frameCache.end()) ? nullptr : it->second.get();
}

void Editor::fillFrameCache()
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   dropStaleFrameCache();
   const auto start = std::chrono::steady_clock::now();
   // Nearest frames first, so onion skins and the filmstrip around the playhead fill first.
   for (int distance = 0; distance <= a->frameCount; ++distance)
   {
      for (int f : {_frame - distance, _frame + distance})
      {
         const int wrapped = wrapFrame(f, a->frameCount);
         if (_frameCache.contains(wrapped))
         {
            continue;
         }
         auto rendered = std::make_unique<RenderedFrame>();
         renderInto(*rendered, samplePose(rig(), *a, wrapped));
         _frameCache[wrapped] = std::move(rendered);
         if (millisecondsSince(start) > frameCacheBudgetMs)
         {
            return;
         }
      }
   }
}

void Editor::watchFiles()
{
   if (!hasProject() || (millisecondsSince(_lastWatch) < fileWatchSeconds * 1000.0))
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

// --- UI ------------------------------------------------------------------------------------

void Editor::showStatus(const std::string& message)
{
   _status = message;
   _statusTime = std::chrono::steady_clock::now();
}

void Editor::openCommandPalette(const std::string& query)
{
   _commandPalette->open(query);
}

void Editor::openNewCyclePopup()
{
   _newCycleDialog->open();
}

void Editor::openMotionFromVideo(const std::filesystem::path& video)
{
   if (hasProject())
   {
      _motionFromVideoDialog->open(video);
   }
}

void Editor::openExportDialog()
{
   if (hasProject())
   {
      _exportDialog->open();
   }
}

const Command* Editor::findCommand(std::string_view name) const
{
   const auto it = std::ranges::find(_commands, name, &Command::name);
   return (it == _commands.end()) ? nullptr : &*it;
}

void Editor::runCommand(std::string_view name)
{
   if (const Command* c = findCommand(name); (c != nullptr) && c->isEnabled())
   {
      c->run();
   }
}

void Editor::choosePathToOpen()
{
   if (!hasNativeFileDialog())
   {
      _openRequested = true;
   }
   else if (const auto file = askForFileToOpen(FileChoice::ProjectOrDrawing))
   {
      openFile(*file);
   }
}

void Editor::addCommand(
   std::string name,
   std::string shortcutLabel,
   ImGuiKeyChord chord,
   std::function<void()> run,
   std::function<bool()> isEnabled
)
{
   _commands.push_back({std::move(name), std::move(shortcutLabel), chord, std::move(run), std::move(isEnabled)});
}

void Editor::registerCommands()
{
   auto hasProjectCheck = [this] { return hasProject(); };
   auto hasAnimation = [this] { return animation() != nullptr; };
   auto add = [this](std::string name, std::string label, ImGuiKeyChord chord, std::function<void()> run, std::function<bool()> enabled)
   { addCommand(std::move(name), std::move(label), chord, std::move(run), std::move(enabled)); };
   auto always = [] { return true; };

   // First, so their shortcuts win while Rig mode is on and while keys are selected.
   registerRigCommands();
   registerKeyCommands();
   registerImportCommands();
   registerSlotCommands();

   add("Open project or Spine skeleton...", "Ctrl+O", ImGuiMod_Ctrl | ImGuiKey_O, [this] { choosePathToOpen(); }, always);
   add("Save", "Ctrl+S", ImGuiMod_Ctrl | ImGuiKey_S, [this] { saveProject(); }, hasProjectCheck);
   add("Export...", "Ctrl+E", ImGuiMod_Ctrl | ImGuiKey_E, [this] { openExportDialog(); }, hasProjectCheck);
   add("Export all animations now (last settings)", "", 0, [this] { exportAll(); }, hasProjectCheck);
   add("Undo", "Ctrl+Z", ImGuiMod_Ctrl | ImGuiKey_Z, [this] { undo(); }, [this] { return _history.canUndo(); });
   add("Redo", "Ctrl+Y", ImGuiMod_Ctrl | ImGuiKey_Y, [this] { redo(); }, [this] { return _history.canRedo(); });
   add("Redo ", "Ctrl+Shift+Z", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, [this] { redo(); }, [this] { return _history.canRedo(); });
   add("Play / pause", "Space", ImGuiKey_Space, [this] { togglePlay(); }, hasAnimation);
   add("Previous frame", ",", ImGuiKey_Comma, [this] { stepFrame(-1); }, hasAnimation);
   add("Next frame", ".", ImGuiKey_Period, [this] { stepFrame(1); }, hasAnimation);
   add("First frame", "Home", ImGuiKey_Home, [this] { setFrame(0); }, hasAnimation);
   add("Last frame", "End", ImGuiKey_End, [this] { setFrame(animation()->frameCount - 1); }, hasAnimation);
   add(
      "Flip the bend of the selected arm or leg",
      "Shift+B",
      ImGuiMod_Shift | ImGuiKey_B,
      [this] { flipSelectedBend(); },
      [this] { return canFlipSelectedBend(); }
   );
   add("Key the full pose on this frame", "K", ImGuiKey_K, [this] { keyCurrentPose(); }, hasAnimation);
   add("New skin", "", 0, [this] { _skinsPanel->addSkin(*this, false); }, hasProjectCheck);
   add(
      "Show the next skin",
      "",
      0,
      [this] { showSkin((shownSkin() + 1 < static_cast<int>(rig().skins.size())) ? shownSkin() + 1 : defaultSkin); },
      [this] { return hasProject() && !rig().skins.empty(); }
   );
   add(
      "Toggle auto key",
      "Shift+K",
      ImGuiMod_Shift | ImGuiKey_K,
      [this]
      {
         isAutoKeyOn = !isAutoKeyOn;
         showStatus(isAutoKeyOn ? "Auto key on: every change is keyed" : "Auto key off: press K to key changes");
      },
      always
   );
   add(
      "Delete keys on this frame",
      "Delete",
      ImGuiKey_Delete,
      [this] { edit("delete keys", [this] { removeKeysAt(*animation(), _frame); }); },
      hasAnimation
   );
   add(
      "Copy pose",
      "Ctrl+C",
      ImGuiMod_Ctrl | ImGuiKey_C,
      [this]
      {
         clipboardPose = pose();
         clipboardKeys.reset();
         showStatus("Pose copied");
      },
      hasProjectCheck
   );
   add(
      "Paste pose (keys it)",
      "Ctrl+V",
      ImGuiMod_Ctrl | ImGuiKey_V,
      [this] { edit("paste pose", [this] { keyPose(rig(), *animation(), _frame, *clipboardPose, KeyScope::Everything); }); },
      [this] { return (animation() != nullptr) && clipboardPose.has_value(); }
   );
   add(
      "Mirror pose (swap front and back limbs)",
      "M",
      ImGuiKey_M,
      [this]
      {
         const Pose mirrored = mirroredPose(rig(), pose());
         edit("mirror pose", [&] { keyPose(rig(), *animation(), _frame, mirrored, KeyScope::Everything); });
      },
      hasAnimation
   );
   add(
      "Build second half from first half (mirrored)",
      "Ctrl+M",
      ImGuiMod_Ctrl | ImGuiKey_M,
      [this] { edit("mirror first half", [this] { mirrorFirstHalf(rig(), *animation()); }); },
      hasAnimation
   );
   add(
      "Close the loop (key frame 0 at the end)",
      "L",
      ImGuiKey_L,
      [this] { edit("close loop", [this] { closeLoop(rig(), *animation()); }); },
      hasAnimation
   );
   add(
      "Insert a frame here",
      "Insert",
      ImGuiKey_Insert,
      [this] { edit("insert frame", [this] { insertFrames(*animation(), _frame, 1); }); },
      hasAnimation
   );
   add(
      "Delete this frame",
      "Ctrl+Delete",
      ImGuiMod_Ctrl | ImGuiKey_Delete,
      [this] { edit("delete frame", [this] { deleteFrames(*animation(), _frame, 1); }); },
      hasAnimation
   );
   add("Reverse animation", "", 0, [this] { edit("reverse", [this] { reverseAnimation(*animation()); }); }, hasAnimation);
   add("New cycle...", "Ctrl+N", ImGuiMod_Ctrl | ImGuiKey_N, [this] { openNewCyclePopup(); }, hasProjectCheck);
   add("Motion from video...", "", 0, [this] { openMotionFromVideo(); }, hasProjectCheck);
   add("Rename animation", "F2", ImGuiKey_F2, [this] { _animationsPanel->startRename(_animationIndex); }, hasAnimation);
   add(
      "Duplicate animation",
      "Ctrl+D",
      ImGuiMod_Ctrl | ImGuiKey_D,
      [this]
      {
         edit(
            "duplicate animation",
            [this]
            {
               Animation copy = *animation();
               copy.name += "_copy";
               _project->spine.animations.push_back(copy);
            }
         );
         selectAnimation(static_cast<int>(_project->spine.animations.size()) - 1);
      },
      hasAnimation
   );
   add("Delete animation", "", 0, [this] { deleteAnimation(_animationIndex); }, hasAnimation);
   add("Pose tool (rotate, drag hands and feet)", "Q", ImGuiKey_Q, [this] { tool = PoseTool::Pose; }, always);
   add("Move tool (translate bones)", "W", ImGuiKey_W, [this] { tool = PoseTool::Move; }, always);
   add("Chain tool (drag a tip, bend the bones above)", "E", ImGuiKey_E, [this] { tool = PoseTool::Chain; }, always);
   add("Toggle onion skin", "O", ImGuiKey_O, [this] { view.onion.enabled = !view.onion.enabled; }, always);
   add("Toggle pixel grid", "G", ImGuiKey_G, [this] { view.showPixelGrid = !view.showPixelGrid; }, always);
   add("Toggle bones", "B", ImGuiKey_B, [this] { view.showBones = !view.showBones; }, always);
   add(
      "Toggle reference ghost (game frame behind the puppet)",
      "F",
      ImGuiKey_F,
      [this] { view.showReferenceGhost = !view.showReferenceGhost; },
      always
   );
   add("Toggle motion path", "P", ImGuiKey_P, [this] { view.showMotionPath = !view.showMotionPath; }, always);
   add("Fit the puppet into the stage", "Z", 0, [this] { _viewportPanel->requestFit(); }, hasProjectCheck);
   add("Switch between keys and curves", "Ctrl+G", ImGuiMod_Ctrl | ImGuiKey_G, [this] { toggleGraph(); }, hasProjectCheck);
   add("Reset panel layout", "", 0, [this] { _layoutResetRequested = true; }, always);
   add("Command palette", "Ctrl+K", ImGuiMod_Ctrl | ImGuiKey_K, [this] { openCommandPalette(); }, always);
   for (const EasingPreset& preset : easingPresets())
   {
      const Curve curve = preset.curve;
      add(
         std::string("Easing on this frame: ") + preset.label,
         "",
         0,
         [this, curve] { edit("set easing", [&] { setCurveAt(*animation(), _frame, curve); }); },
         hasAnimation
      );
   }
}

void Editor::handleShortcuts()
{
   const ImGuiIO& io = ImGui::GetIO();
   if (io.WantTextInput || _commandPalette->isOpen() || (ImGui::GetTopMostAndVisiblePopupModal() != nullptr))
   {
      return;
   }
   for (const Command& c : _commands)
   {
      if ((c.chord != 0) && ImGui::IsKeyChordPressed(c.chord) && c.isEnabled())
      {
         c.run();
         return;
      }
   }
}

void Editor::drawFrame()
{
   watchFiles();
   handleShortcuts();
   advancePlayback();
   drawMenuBar();
   _toolbar->draw(*this);
   drawDockspace();

   if (hasProject())
   {
      _animationsPanel->draw(*this);
      _poseLibraryPanel->draw(*this);
      _skinsPanel->draw(*this);
      _viewportPanel->draw(*this);
      _pixelPanel->draw(*this);
      _previewPanel->draw(*this);
      _timelinePanel->draw(*this);
      _curvePanel->draw(*this);
      applyGraphToggle();
      _propertiesPanel->draw(*this);
      _eventPopup->draw(*this);
      _rigPanel->draw(*this);
      _exportDialog->draw(*this);
      _motionFromVideoDialog->draw(*this);
   }
   else
   {
      drawWelcome();
   }
   _commandPalette->draw(*this);
   _newCycleDialog->draw(*this);
   drawOpenPopup();
   drawRigPathPopup();
   drawStatusBar();
   if (hasProject())
   {
      fillFrameCache();
   }
}

void Editor::drawDockspace()
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const float top = MainToolbar::height();
   const float statusHeight = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + top});
   ImGui::SetNextWindowSize({viewport->WorkSize.x, viewport->WorkSize.y - top - statusHeight});
   ImGui::SetNextWindowViewport(viewport->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                  ImGuiWindowFlags_NoNavFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(4), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::appBackground);
   ImGui::Begin("##dockspace", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
   // The id names the layout version: a new set of panels gets its own default layout instead
   // of an old saved one that does not know them.
   const ImGuiID dockId = ImGui::GetID("main_dockspace_v3");
   if (_layoutResetRequested || (ImGui::DockBuilderGetNode(dockId) == nullptr))
   {
      buildDefaultLayout(dockId);
      _layoutResetRequested = false;
   }
   ImGui::DockSpace(dockId, {0, 0}, ImGuiDockNodeFlags_NoWindowMenuButton);
   ImGui::End();
}

void Editor::buildDefaultLayout(ImGuiID dockspace)
{
   // Shares of the window, kept within sizes in which the panels' contents fit.
   constexpr float leftShare = 0.17f;
   constexpr float rightShare = 0.29f;
   constexpr float timelineShare = 0.36f;
   constexpr float propertiesShare = 0.44f;
   constexpr float leftWidth[] = {250.0f, 340.0f};
   constexpr float rightWidth[] = {340.0f, 560.0f};
   constexpr float timelineHeight[] = {220.0f, 420.0f};
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const ImVec2 size = viewport->WorkSize;
   const float left = std::clamp(size.x * leftShare, theme::px(leftWidth[0]), theme::px(leftWidth[1])) / size.x;
   const float right = std::clamp(size.x * rightShare, theme::px(rightWidth[0]), theme::px(rightWidth[1])) / size.x;
   const float timeline = std::clamp(size.y * timelineShare, theme::px(timelineHeight[0]), theme::px(timelineHeight[1])) / size.y;

   ImGui::DockBuilderRemoveNode(dockspace);
   ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
   ImGui::DockBuilderSetNodeSize(dockspace, size);
   ImGuiID center = dockspace;
   const ImGuiID leftNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, left, nullptr, &center);
   ImGuiID rightNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, right / (1.0f - left), nullptr, &center);
   const ImGuiID bottomNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, timeline, nullptr, &center);
   const ImGuiID propertiesNode = ImGui::DockBuilderSplitNode(rightNode, ImGuiDir_Down, propertiesShare, nullptr, &rightNode);
   ImGui::DockBuilderDockWindow(AnimationsPanel::windowName, leftNode);
   ImGui::DockBuilderDockWindow(PoseLibraryPanel::windowName, leftNode);
   ImGui::DockBuilderDockWindow(RigPanel::windowName, leftNode);
   ImGui::DockBuilderDockWindow(SkinsPanel::windowName, leftNode);
   ImGui::DockBuilderDockWindow(ViewportPanel::windowName, center);
   ImGui::DockBuilderDockWindow(PixelPanel::windowName, rightNode);
   ImGui::DockBuilderDockWindow(PreviewPanel::windowName, rightNode);
   ImGui::DockBuilderDockWindow(PropertiesPanel::windowName, propertiesNode);
   ImGui::DockBuilderDockWindow(TimelinePanel::windowName, bottomNode);
   ImGui::DockBuilderDockWindow(CurvePanel::windowName, bottomNode);
   ImGui::DockBuilderFinish(dockspace);
   // The Animations and Timeline tabs are the ones shown first in their columns.
   ImGui::SetWindowFocus(TimelinePanel::windowName);
   ImGui::SetWindowFocus(AnimationsPanel::windowName);
}

void Editor::toggleGraph()
{
   _panelToFocus = _curvePanel->isShown() ? TimelinePanel::windowName : CurvePanel::windowName;
}

// Runs after the panels each frame until the asked-for tab is on screen: before the first
// frames the dock layout is still being built and can pick its own tab.
void Editor::applyGraphToggle()
{
   if (_panelToFocus == nullptr)
   {
      return;
   }
   const bool wantsGraph = _panelToFocus == CurvePanel::windowName;
   if (_curvePanel->isShown() == wantsGraph)
   {
      _panelToFocus = nullptr;
      return;
   }
   ImGui::SetWindowFocus(_panelToFocus);
}

void Editor::drawMenuItem(std::string_view commandName)
{
   const Command* c = findCommand(commandName);
   if ((c != nullptr) && ImGui::MenuItem(c->name.c_str(), c->shortcutLabel.c_str(), false, c->isEnabled()))
   {
      c->run();
   }
}

void Editor::drawMenuBar()
{
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {theme::px(8), theme::px(6)});
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(10), theme::px(6)});
   const bool open = ImGui::BeginMainMenuBar();
   ImGui::PopStyleVar(2);
   if (!open)
   {
      return;
   }
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(8), theme::px(8)});
   drawFileMenu();
   drawEditMenu();
   drawAnimationMenu();
   drawViewMenu();
   if (ImGui::BeginMenu("Help"))
   {
      drawMenuItem("Command palette");
      ImGui::Separator();
      ImGui::MenuItem("Kinetik " KINETIK_VERSION, nullptr, false, false);
      ImGui::EndMenu();
   }
   ImGui::PopStyleVar();
   ImGui::EndMainMenuBar();
}

void Editor::drawFileMenu()
{
   if (!ImGui::BeginMenu("File"))
   {
      return;
   }
   drawMenuItem("New character");
   drawMenuItem("Open project or Spine skeleton...");
   if (ImGui::BeginMenu("Open recent", !_recentFiles.empty()))
   {
      // A copy: opening a file reorders the list.
      for (const std::string& f : std::vector<std::string>(_recentFiles))
      {
         if (ImGui::MenuItem(f.c_str()))
         {
            openProject(f);
         }
      }
      ImGui::EndMenu();
   }
   drawMenuItem("Save");
   ImGui::Separator();
   for (const Importer& importer : _importers.all())
   {
      if (!importer.fileMenuCommand.empty())
      {
         drawMenuItem(importer.fileMenuCommand);
      }
   }
   drawMenuItem("Update parts from the layered file");
   ImGui::Separator();
   drawMenuItem("Export...");
   ImGui::EndMenu();
}

void Editor::drawEditMenu()
{
   if (!ImGui::BeginMenu("Edit"))
   {
      return;
   }
   const std::string undoLabel = _history.canUndo() ? "Undo " + _history.nextUndoLabel() : std::string("Undo");
   if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, _history.canUndo()))
   {
      undo();
   }
   drawMenuItem("Redo");
   ImGui::Separator();
   drawMenuItem("Copy pose");
   drawMenuItem("Paste pose (keys it)");
   ImGui::Separator();
   drawMenuItem("Key the full pose on this frame");
   drawMenuItem("Delete keys on this frame");
   drawMenuItem("Toggle auto key");
   ImGui::EndMenu();
}

void Editor::drawAnimationMenu()
{
   if (!ImGui::BeginMenu("Animation"))
   {
      return;
   }
   drawMenuItem("New cycle...");
   drawMenuItem("Motion from video...");
   drawMenuItem("Rename animation");
   drawMenuItem("Duplicate animation");
   drawMenuItem("Reverse animation");
   drawMenuItem("Delete animation");
   ImGui::Separator();
   drawMenuItem("Mirror pose (swap front and back limbs)");
   drawMenuItem("Build second half from first half (mirrored)");
   drawMenuItem("Close the loop (key frame 0 at the end)");
   drawMenuItem("Insert a frame here");
   drawMenuItem("Delete this frame");
   ImGui::EndMenu();
}

void Editor::drawViewMenu()
{
   if (!ImGui::BeginMenu("View"))
   {
      return;
   }
   ImGui::MenuItem("Bones", "B", &view.showBones);
   ImGui::MenuItem("Onion skin", "O", &view.onion.enabled);
   ImGui::MenuItem("Reference ghost", "F", &view.showReferenceGhost);
   ImGui::MenuItem("Pixel grid", "G", &view.showPixelGrid);
   ImGui::MenuItem("Motion path", "P", &view.showMotionPath);
   ImGui::MenuItem("Sprite cell", nullptr, &view.showCell);
   ImGui::Separator();
   drawMenuItem("Fit the puppet into the stage");
   drawMenuItem("Switch between keys and curves");
   drawMenuItem("Reset panel layout");
   ImGui::EndMenu();
}

void Editor::drawWelcome()
{
   ImGui::Begin(ViewportPanel::windowName);
   const ImVec2 available = ImGui::GetContentRegionAvail();
   const float width = std::min(available.x - theme::px(welcomeMargin), theme::px(welcomeWidth));
   const float listHeight = static_cast<float>(_recentFiles.size()) * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y);
   const float contentHeight = theme::px(welcomeHeightWithoutRecent) + listHeight;
   const float left = (available.x - width) * 0.5f;
   ImGui::SetCursorPos(
      {ImGui::GetCursorPosX() + left, ImGui::GetCursorPosY() + std::max(0.0f, (available.y - contentHeight) * welcomeTopShare)}
   );
   ImGui::BeginGroup();
   ImGui::PushFont(theme::titleFont());
   ImGui::TextUnformatted("Kinetik");
   ImGui::PopFont();
   ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
   ui::hint("Pose a cutout character with IK and get pixel-art sprite frames out.");
   ImGui::PopTextWrapPos();
   ImGui::Dummy({0, theme::px(8)});
   if (ui::primaryButton(ICON_FA_FOLDER_OPEN "  Open project...", {width, ImGui::GetFrameHeight() * welcomeOpenButtonHeight}))
   {
      choosePathToOpen();
   }
   ui::tooltip("A project (*.kinetik.json, *.puppet.json) or a Spine skeleton (*.json)", "Ctrl+O");
   ImGui::Dummy({0, theme::px(2)});
   if (ImGui::Button(ICON_FA_PERSON_CIRCLE_PLUS "  New character", {width, ImGui::GetFrameHeight() * welcomeOpenButtonHeight}))
   {
      newCharacter();
   }
   ui::tooltip("Start from your own part images: drop them in, place the joints, connect them");
   ImGui::Dummy({0, theme::px(4)});
   for (const Importer& importer : _importers.all())
   {
      if (importer.startButton.empty())
      {
         continue;
      }
      if (ImGui::Button(importer.startButton.c_str(), {width, 0}))
      {
         runCommand(importer.fileMenuCommand);
      }
      ui::tooltip(importer.startTooltip.c_str());
      ImGui::Dummy({0, theme::px(4)});
   }
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textFaint);
   ImGui::TextUnformatted("or drop any of these files onto this window");
   ImGui::PopStyleColor();
   if (!_recentFiles.empty())
   {
      ImGui::Dummy({0, theme::px(12)});
      ui::heading("Recent");
      // A copy: opening a file reorders the list.
      for (const std::string& file : std::vector<std::string>(_recentFiles))
      {
         drawRecentFileRow(file, width);
      }
   }
   ImGui::EndGroup();
   ImGui::End();

   for (const char* name : {AnimationsPanel::windowName, PixelPanel::windowName, PropertiesPanel::windowName, TimelinePanel::windowName})
   {
      ImGui::Begin(name);
      ui::emptyState("", "No project open");
      ImGui::End();
   }
}

void Editor::drawRecentFileRow(const std::string& file, float width)
{
   const std::filesystem::path path(file);
   const std::string label = std::string(ICON_FA_FILE "  ") + path.filename().string();
   ImGui::PushID(file.c_str());
   if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_None, {width, ImGui::GetFrameHeight()}))
   {
      openProject(file);
   }
   ui::tooltip(file.c_str());
   // The folder, dim and right-aligned in the row, cut at the left when it is too long.
   const ImVec2 rowMin = ImGui::GetItemRectMin();
   const ImVec2 rowMax = ImGui::GetItemRectMax();
   const std::string folder = path.parent_path().string();
   const float nameEnd = rowMin.x + ImGui::CalcTextSize(label.c_str()).x + theme::px(recentFolderGap);
   const float folderWidth = ImGui::CalcTextSize(folder.c_str()).x;
   const float folderX = std::max(nameEnd, rowMax.x - folderWidth - theme::px(recentFolderMargin));
   const float textY = rowMin.y + (rowMax.y - rowMin.y - ImGui::GetFontSize()) * 0.5f;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect({nameEnd, rowMin.y}, rowMax, true);
   draw->AddText({folderX, textY}, theme::color(theme::textFaint), folder.c_str());
   draw->PopClipRect();
   ImGui::PopID();
}

void Editor::drawOpenPopup()
{
   if (_openRequested)
   {
      ImGui::OpenPopup("Open");
      _openRequested = false;
   }
   if (!ImGui::BeginPopupModal("Open", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   ImGui::SetNextItemWidth(theme::px(420));
   ImGui::InputTextWithHint("##path", "path to a .kinetik.json, Spine .json, .psd or .aseprite", _openPath, sizeof(_openPath));
   if (ImGui::Button("Cancel"))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ui::primaryButton("Open"))
   {
      openFile(_openPath);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

void Editor::drawStatusBar()
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const float height = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + viewport->WorkSize.y - height});
   ImGui::SetNextWindowSize({viewport->WorkSize.x, height});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(12), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::appBackground);
   ImGui::Begin("##status", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
   ImGui::AlignTextToFramePadding();
   drawEditingState();
   drawStatusMessage();
   ImGui::End();
}

// Left side of the status bar: what is being edited, with which tool, and unkeyed changes.
void Editor::drawEditingState()
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
   if (hasProject())
   {
      const Animation* a = animation();
      if (_isRigMode)
      {
         ImGui::Text(ICON_FA_PERSON_RAYS "  Rig mode    %s", (rigTool == RigTool::Arrange) ? "Arrange parts" : "Draw bones");
      }
      else if (a != nullptr)
      {
         ImGui::Text(ICON_FA_FILM "  %s    Frame %d / %d    %s", a->name.c_str(), _frame, a->frameCount, toolName(tool));
      }
      else
      {
         ImGui::Text(ICON_FA_PERSON "  Setup pose    %s", toolName(tool));
      }
      if (hasUnkeyedChanges())
      {
         ImGui::SameLine(0, theme::px(16));
         ImGui::TextColored(theme::warning, ICON_FA_TRIANGLE_EXCLAMATION "  Unkeyed changes: press K to key them");
      }
   }
   else
   {
      ImGui::TextUnformatted("No project open");
   }
   ImGui::PopStyleColor();
}

// Right side of the status bar: the last message, fading out.
void Editor::drawStatusMessage()
{
   const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - _statusTime).count();
   if (!_status.empty() && (age < statusSeconds))
   {
      const float alpha = static_cast<float>(std::clamp((statusSeconds - age) / statusFadeSeconds, 0.0, 1.0));
      const float width = ImGui::CalcTextSize(_status.c_str()).x;
      ImGui::SameLine(std::max(ImGui::GetCursorPosX() + theme::px(24), ImGui::GetWindowWidth() - width - theme::px(12)));
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{theme::text.x, theme::text.y, theme::text.z, alpha});
      ImGui::TextUnformatted(_status.c_str());
      ImGui::PopStyleColor();
   }
}
