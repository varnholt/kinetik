#include "editor/editor.h"

#include <imgui_internal.h>

#include <cmath>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

#include "core/cycle_tools.h"
#include "editor/command_palette.h"
#include "editor/export_panel.h"
#include "editor/inspector_panel.h"
#include "editor/pixel_panel.h"
#include "editor/pose_library_panel.h"
#include "editor/timeline_panel.h"
#include "editor/viewport_panel.h"
#include "exporters/export_all.h"
#include "pixel/frame_renderer.h"
#include "pixel/shrinker.h"

namespace
{
constexpr const char* recentFilesName = "pixelpuppet_recent.txt";
constexpr size_t maxRecentFiles = 8;
constexpr double frameCacheBudgetMs = 10.0;
constexpr double statusSeconds = 6.0;
constexpr double fileWatchSeconds = 1.0;
constexpr int defaultCycleFrames = 8;
constexpr int defaultCycleFps = 12;

std::vector<std::string> loadRecentFiles()
{
   std::vector<std::string> files;
   std::ifstream in(recentFilesName);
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
    : _current(std::make_unique<RenderedFrame>()),
      _viewport(std::make_unique<ViewportPanel>()),
      _timeline(std::make_unique<TimelinePanel>()),
      _pixel(std::make_unique<PixelPanel>()),
      _inspector(std::make_unique<InspectorPanel>()),
      _poseLibrary(std::make_unique<PoseLibraryPanel>()),
      _export(std::make_unique<ExportPanel>()),
      _palette(std::make_unique<CommandPalette>())
{
   _recentFiles = loadRecentFiles();
   registerCommands();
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
   _project = std::move(*opened);
   _history.clear();
   _pendingPose.reset();
   _playing = false;
   _selectedBone = -1;
   _revision = _savedRevision = _revision + 1;
   _frameCache.clear();
   selectAnimation(_project->spine.animations.empty() ? -1 : 0);
   reloadReference();

   const std::string file = _project->projectFile().string();
   std::erase(_recentFiles, file);
   _recentFiles.insert(_recentFiles.begin(), file);
   if (_recentFiles.size() > maxRecentFiles)
   {
      _recentFiles.resize(maxRecentFiles);
   }
   saveRecentFiles(_recentFiles);
   showStatus("Opened " + file);
}

void Editor::saveProject()
{
   if (!hasProject())
   {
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
   const ExportReport report = exportAnimations(*_project, all);
   _export->setLastReport(report);
   if (report.errors.empty())
   {
      showStatus("Exported " + std::to_string(report.written.size()) + " files to " + _project->resolve(_project->settings.exports.folder).string());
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
      return "Pixel Puppet";
   }
   const bool dirty = _revision != _savedRevision;
   return std::string(dirty ? "* " : "") + _project->projectFile().filename().string() + " - Pixel Puppet";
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
   _animationIndex = index;
   _pendingPose.reset();
   _playing = false;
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
   setFrame(((_frame + delta) % count + count) % count);
}

void Editor::selectBone(int bone)
{
   _selectedBone = bone;
}

const Pose& Editor::pose()
{
   if (_pendingPose)
   {
      return *_pendingPose;
   }
   if (!_shownPoseValid)
   {
      const Animation* a = animation();
      _shownPose = (a != nullptr) ? samplePose(rig(), *a, _frame) : setupPose(rig());
      _shownPoseValid = true;
   }
   return _shownPose;
}

// --- editing -------------------------------------------------------------------------------

DocumentSnapshot Editor::snapshot(const std::string& label) const
{
   return {_project->spine.rig, _project->spine.animations, _project->poses, label};
}

void Editor::restoreSnapshot(DocumentSnapshot s)
{
   _project->spine.rig = std::move(s.rig);
   _project->spine.animations = std::move(s.animations);
   _project->poses = std::move(s.poses);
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

void Editor::documentChanged()
{
   ++_revision;
   invalidateRenders();
}

void Editor::invalidateRenders()
{
   _shownPoseValid = false;
   _currentValid = false;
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
   if (!autoKey)
   {
      _pendingPose = newPose;
      _currentValid = false;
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
   edit("change attachment",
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
        });
}

void Editor::setIkValue(int constraint, const IkValue& value)
{
   Animation* a = animation();
   edit("change IK",
        [&]
        {
           if (a == nullptr)
           {
              _project->spine.rig.ikConstraints[constraint].bendPositive = value.bendPositive;
              _project->spine.rig.ikConstraints[constraint].mix = value.mix;
              return;
           }
           setKey(a->ik[constraint], _frame, value);
        });
}

void Editor::keyCurrentPose()
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   const Pose shown = pose();
   edit("key pose",
        [&]
        {
           keyPose(rig(), *a, _frame, shown, KeyScope::Everything);
           _pendingPose.reset();
        });
   showStatus("Keyed the full pose at frame " + std::to_string(_frame));
}

// --- playback ------------------------------------------------------------------------------

void Editor::togglePlay()
{
   if (animation() == nullptr)
   {
      return;
   }
   _playing = !_playing;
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
   if (!_playing || (a == nullptr))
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
            _playing = false;
            _playIndex = order.size() - 1;
            break;
         }
         _playIndex = 0;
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

RenderedFrame& Editor::current()
{
   if (!_currentValid && hasProject())
   {
      const CellLayout c = cell();
      _current->large = renderLarge(*_project, pose(), c);
      ShrinkSettings shrink = _project->settings.pixel.shrink;
      shrink.scale = _project->settings.pixel.scale;
      _current->sprite = shrinkToSprite(_current->large, _project->palette, shrink);
      _current->largeTexture.upload(_current->large);
      _current->spriteTexture.upload(_current->sprite);
      _currentValid = true;
   }
   return *_current;
}

RenderedFrame* Editor::cachedFrame(int frame)
{
   if ((_frameCacheRevision != _revision) || (_frameCacheAnimation != _animationIndex))
   {
      _frameCache.clear();
      _frameCacheRevision = _revision;
      _frameCacheAnimation = _animationIndex;
   }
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
   cachedFrame(0);  // drops a stale cache
   const auto start = std::chrono::steady_clock::now();
   const CellLayout c = cell();
   // Nearest frames first, so onion skins and the filmstrip around the playhead fill first.
   for (int distance = 0; distance <= a->frameCount; ++distance)
   {
      for (int f : {_frame - distance, _frame + distance})
      {
         const int wrapped = ((f % a->frameCount) + a->frameCount) % a->frameCount;
         if (_frameCache.contains(wrapped))
         {
            continue;
         }
         auto rendered = std::make_unique<RenderedFrame>();
         rendered->large = renderLarge(*_project, samplePose(rig(), *a, wrapped), c);
         ShrinkSettings shrink = _project->settings.pixel.shrink;
         shrink.scale = _project->settings.pixel.scale;
         rendered->sprite = shrinkToSprite(rendered->large, _project->palette, shrink);
         rendered->largeTexture.upload(rendered->large);
         rendered->spriteTexture.upload(rendered->sprite);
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
}

// --- UI ------------------------------------------------------------------------------------

void Editor::showStatus(const std::string& message)
{
   _status = message;
   _statusTime = std::chrono::steady_clock::now();
}

void Editor::openCommandPalette()
{
   _palette->open();
}

void Editor::choosePathToOpen()
{
#ifdef _WIN32
   wchar_t file[MAX_PATH] = {};
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = L"Puppet projects and Spine skeletons (*.json)\0*.json\0All files\0*.*\0";
   ofn.lpstrFile = file;
   ofn.nMaxFile = MAX_PATH;
   ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
   if (GetOpenFileNameW(&ofn))
   {
      openProject(std::filesystem::path(file));
   }
#else
   _openRequested = true;
#endif
}

void Editor::registerCommands()
{
   auto hasProjectCheck = [this] { return hasProject(); };
   auto hasAnimation = [this] { return animation() != nullptr; };
   auto add = [this](std::string name, std::string label, ImGuiKeyChord chord, std::function<void()> run, std::function<bool()> enabled)
   { _commands.push_back({std::move(name), std::move(label), chord, std::move(run), std::move(enabled)}); };
   auto always = [] { return true; };

   add("Open project or Spine skeleton...", "Ctrl+O", ImGuiMod_Ctrl | ImGuiKey_O, [this] { choosePathToOpen(); }, always);
   add("Save", "Ctrl+S", ImGuiMod_Ctrl | ImGuiKey_S, [this] { saveProject(); }, hasProjectCheck);
   add("Export all animations", "Ctrl+E", ImGuiMod_Ctrl | ImGuiKey_E, [this] { exportAll(); }, hasProjectCheck);
   add("Undo", "Ctrl+Z", ImGuiMod_Ctrl | ImGuiKey_Z, [this] { undo(); }, [this] { return _history.canUndo(); });
   add("Redo", "Ctrl+Y", ImGuiMod_Ctrl | ImGuiKey_Y, [this] { redo(); }, [this] { return _history.canRedo(); });
   add("Redo ", "Ctrl+Shift+Z", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, [this] { redo(); }, [this] { return _history.canRedo(); });
   add("Play / pause", "Space", ImGuiKey_Space, [this] { togglePlay(); }, hasAnimation);
   add("Previous frame", ",", ImGuiKey_Comma, [this] { stepFrame(-1); }, hasAnimation);
   add("Next frame", ".", ImGuiKey_Period, [this] { stepFrame(1); }, hasAnimation);
   add("First frame", "Home", ImGuiKey_Home, [this] { setFrame(0); }, hasAnimation);
   add("Last frame", "End", ImGuiKey_End, [this] { setFrame(animation()->frameCount - 1); }, hasAnimation);
   add("Key the full pose on this frame", "K", ImGuiKey_K, [this] { keyCurrentPose(); }, hasAnimation);
   add("Toggle auto key", "Shift+K", ImGuiMod_Shift | ImGuiKey_K,
       [this]
       {
          autoKey = !autoKey;
          showStatus(autoKey ? "Auto key on: every change is keyed" : "Auto key off: press K to key changes");
       },
       always);
   add("Delete keys on this frame", "Delete", ImGuiKey_Delete, [this] { edit("delete keys", [this] { removeKeysAt(*animation(), _frame); }); }, hasAnimation);
   add("Copy pose", "Ctrl+C", ImGuiMod_Ctrl | ImGuiKey_C,
       [this]
       {
          clipboardPose = pose();
          showStatus("Pose copied");
       },
       hasProjectCheck);
   add("Paste pose (keys it)", "Ctrl+V", ImGuiMod_Ctrl | ImGuiKey_V,
       [this] { edit("paste pose", [this] { keyPose(rig(), *animation(), _frame, *clipboardPose, KeyScope::Everything); }); },
       [this] { return (animation() != nullptr) && clipboardPose.has_value(); });
   add("Mirror pose (swap front and back limbs)", "M", ImGuiKey_M,
       [this]
       {
          const Pose mirrored = mirroredPose(rig(), pose());
          edit("mirror pose", [&] { keyPose(rig(), *animation(), _frame, mirrored, KeyScope::Everything); });
       },
       hasAnimation);
   add("Build second half from first half (mirrored)", "Ctrl+M", ImGuiMod_Ctrl | ImGuiKey_M,
       [this] { edit("mirror first half", [this] { mirrorFirstHalf(rig(), *animation()); }); }, hasAnimation);
   add("Close the loop (key frame 0 at the end)", "L", ImGuiKey_L, [this] { edit("close loop", [this] { closeLoop(rig(), *animation()); }); }, hasAnimation);
   add("Insert a frame here", "Insert", ImGuiKey_Insert, [this] { edit("insert frame", [this] { insertFrames(*animation(), _frame, 1); }); }, hasAnimation);
   add("Delete this frame", "Ctrl+Delete", ImGuiMod_Ctrl | ImGuiKey_Delete,
       [this] { edit("delete frame", [this] { deleteFrames(*animation(), _frame, 1); }); }, hasAnimation);
   add("Reverse animation", "", 0, [this] { edit("reverse", [this] { reverseAnimation(*animation()); }); }, hasAnimation);
   add("New cycle...", "Ctrl+N", ImGuiMod_Ctrl | ImGuiKey_N, [this] { openNewCyclePopup(); }, hasProjectCheck);
   add("Duplicate animation", "Ctrl+D", ImGuiMod_Ctrl | ImGuiKey_D,
       [this]
       {
          edit("duplicate animation",
               [this]
               {
                  Animation copy = *animation();
                  copy.name += "_copy";
                  _project->spine.animations.push_back(copy);
               });
          selectAnimation(static_cast<int>(_project->spine.animations.size()) - 1);
       },
       hasAnimation);
   add("Pose tool (rotate, drag hands and feet)", "Q", ImGuiKey_Q, [this] { tool = PoseTool::Pose; }, always);
   add("Move tool (translate bones)", "W", ImGuiKey_W, [this] { tool = PoseTool::Move; }, always);
   add("Chain tool (drag a tip, bend the bones above)", "E", ImGuiKey_E, [this] { tool = PoseTool::Chain; }, always);
   add("Toggle onion skin", "O", ImGuiKey_O, [this] { view.onion.enabled = !view.onion.enabled; }, always);
   add("Toggle pixel grid", "G", ImGuiKey_G, [this] { view.showPixelGrid = !view.showPixelGrid; }, always);
   add("Toggle bones", "B", ImGuiKey_B, [this] { view.showBones = !view.showBones; }, always);
   add("Toggle reference ghost (game frame behind the puppet)", "F", ImGuiKey_F, [this] { view.showReferenceGhost = !view.showReferenceGhost; }, always);
   add("Toggle motion path", "P", ImGuiKey_P, [this] { view.showMotionPath = !view.showMotionPath; }, always);
   add("Command palette", "Ctrl+K", ImGuiMod_Ctrl | ImGuiKey_K, [this] { openCommandPalette(); }, always);
   for (const EasingPreset& preset : easingPresets())
   {
      const Curve curve = preset.curve;
      add(std::string("Easing on this frame: ") + preset.label, "", 0,
          [this, curve] { edit("set easing", [&] { setCurveAt(*animation(), _frame, curve); }); }, hasAnimation);
   }
}

void Editor::handleShortcuts()
{
   const ImGuiIO& io = ImGui::GetIO();
   if (io.WantTextInput || _palette->isOpen())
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
   drawDockspace();
   drawMenuBar();

   if (hasProject())
   {
      drawAnimationsPanel();
      _viewport->draw(*this);
      _pixel->draw(*this);
      _timeline->draw(*this);
      _inspector->draw(*this);
      _poseLibrary->draw(*this);
      _export->draw(*this);
   }
   else
   {
      drawWelcome();
   }
   _palette->draw(*this);
   drawNewCyclePopup();
   drawOpenPopup();
   drawStatusBar();
   if (hasProject())
   {
      fillFrameCache();
   }
}

void Editor::drawDockspace()
{
   const ImGuiViewport* vp = ImGui::GetMainViewport();
   const float statusHeight = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos(vp->WorkPos);
   ImGui::SetNextWindowSize({vp->WorkSize.x, vp->WorkSize.y - statusHeight});
   ImGui::SetNextWindowViewport(vp->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_MenuBar;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::Begin("##dockspace", nullptr, flags);
   ImGui::PopStyleVar(2);
   const ImGuiID dockId = ImGui::GetID("main_dockspace");
   if (!_layoutBuilt && (ImGui::DockBuilderGetNode(dockId) == nullptr))
   {
      ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
      ImGui::DockBuilderSetNodeSize(dockId, vp->WorkSize);
      ImGuiID center = dockId;
      const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.30f, nullptr, &center);
      const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
      ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.36f, nullptr, &center);
      const ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.45f, nullptr, &right);
      ImGui::DockBuilderDockWindow("Animations", left);
      ImGui::DockBuilderDockWindow("Pose library", left);
      ImGui::DockBuilderDockWindow("Puppet", center);
      ImGui::DockBuilderDockWindow("Sprite", right);
      ImGui::DockBuilderDockWindow("Inspector", rightBottom);
      ImGui::DockBuilderDockWindow("Export", rightBottom);
      ImGui::DockBuilderDockWindow("Timeline", bottom);
      ImGui::DockBuilderFinish(dockId);
   }
   _layoutBuilt = true;
   ImGui::DockSpace(dockId);
   ImGui::End();
}

void Editor::drawMenuBar()
{
   if (!ImGui::BeginMainMenuBar())
   {
      return;
   }
   auto item = [this](const char* name)
   {
      for (const Command& c : _commands)
      {
         if (c.name == name)
         {
            if (ImGui::MenuItem(c.name.c_str(), c.shortcutLabel.c_str(), false, c.isEnabled()))
            {
               c.run();
            }
            return;
         }
      }
   };
   if (ImGui::BeginMenu("File"))
   {
      item("Open project or Spine skeleton...");
      if (ImGui::BeginMenu("Open recent", !_recentFiles.empty()))
      {
         for (const std::string& f : std::vector<std::string>(_recentFiles))
         {
            if (ImGui::MenuItem(f.c_str()))
            {
               openProject(f);
            }
         }
         ImGui::EndMenu();
      }
      item("Save");
      item("Export all animations");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Edit"))
   {
      item("Undo");
      item("Redo");
      ImGui::Separator();
      item("Copy pose");
      item("Paste pose (keys it)");
      item("Key the full pose on this frame");
      item("Delete keys on this frame");
      item("Toggle auto key");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("Animation"))
   {
      item("New cycle...");
      item("Duplicate animation");
      ImGui::Separator();
      item("Mirror pose (swap front and back limbs)");
      item("Build second half from first half (mirrored)");
      item("Close the loop (key frame 0 at the end)");
      item("Insert a frame here");
      item("Delete this frame");
      item("Reverse animation");
      ImGui::EndMenu();
   }
   if (ImGui::BeginMenu("View"))
   {
      ImGui::MenuItem("Bones", "B", &view.showBones);
      ImGui::MenuItem("Onion skin", "O", &view.onion.enabled);
      ImGui::MenuItem("Pixel grid", "G", &view.showPixelGrid);
      ImGui::MenuItem("Sprite cell", nullptr, &view.showCell);
      ImGui::MenuItem("Motion path", "P", &view.showMotionPath);
      ImGui::MenuItem("Reference ghost", "F", &view.showReferenceGhost);
      ImGui::Separator();
      item("Command palette");
      ImGui::EndMenu();
   }
   if (_history.canUndo())
   {
      ImGui::TextDisabled("  last change: %s", _history.nextUndoLabel().c_str());
   }
   ImGui::EndMainMenuBar();
}

void Editor::drawWelcome()
{
   ImGui::Begin("Puppet");
   ImGui::TextWrapped("Open a project (*.puppet.json) or a Spine skeleton (*.json) with Ctrl+O, or drop the file onto this window.");
   ImGui::Spacing();
   for (const std::string& f : std::vector<std::string>(_recentFiles))
   {
      if (ImGui::Selectable(f.c_str()))
      {
         openProject(f);
      }
   }
   ImGui::End();
}

void Editor::drawAnimationsPanel()
{
   ImGui::Begin("Animations");
   if (ImGui::Button("New cycle"))
   {
      openNewCyclePopup();
   }
   ImGui::SameLine();
   ImGui::TextDisabled("Ctrl+N");
   ImGui::Separator();

   if (ImGui::Selectable("Setup pose (rig)", _animationIndex < 0))
   {
      selectAnimation(-1);
   }
   auto& animations = _project->spine.animations;
   for (size_t i = 0; i < animations.size(); ++i)
   {
      const std::string label = animations[i].name + "  (" + std::to_string(animations[i].frameCount) + ")";
      if (ImGui::Selectable(label.c_str(), _animationIndex == static_cast<int>(i)))
      {
         selectAnimation(static_cast<int>(i));
      }
   }

   Animation* a = animation();
   if (a == nullptr)
   {
      ImGui::Separator();
      ImGui::TextWrapped("Setup pose: changes here move the rig itself, for every animation.");
      ImGui::End();
      return;
   }

   ImGui::SeparatorText("Properties");
   char name[128];
   std::snprintf(name, sizeof(name), "%s", a->name.c_str());
   if (ImGui::InputText("Name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue) && (name[0] != 0))
   {
      edit("rename", [&] { a->name = name; });
   }
   int frames = a->frameCount;
   if (ImGui::InputInt("Frames", &frames) && (frames >= 1))
   {
      edit("frame count", [&] { a->frameCount = frames; });
   }
   float fps = static_cast<float>(1000.0 / a->frameMilliseconds);
   if (ImGui::DragFloat("Frames per second", &fps, 0.1f, 1.0f, 60.0f, "%.1f"))
   {
      edit("frame rate", [&] { a->frameMilliseconds = 1000.0 / std::max(1.0f, fps); });
   }
   ImGui::TextDisabled("%.0f ms per frame", a->frameMilliseconds);
   int loop = static_cast<int>(a->loopMode);
   if (ImGui::Combo("Playback", &loop, "Loop\0Ping-pong\0Once\0"))
   {
      edit("playback mode", [&] { a->loopMode = static_cast<LoopMode>(loop); });
   }
   int facing = a->facesRight ? 0 : 1;
   if (ImGui::Combo("Drawn facing", &facing, "Right\0Left\0"))
   {
      edit("facing", [&] { a->facesRight = (facing == 0); });
   }
   bool ownCell = a->cell.has_value();
   if (ImGui::Checkbox("Own cell size", &ownCell))
   {
      edit("cell", [&] { a->cell = ownCell ? std::optional<CellLayout>(_project->settings.pixel.cell) : std::nullopt; });
   }
   if (a->cell)
   {
      int size[2] = {a->cell->width, a->cell->height};
      if (ImGui::InputInt2("Cell (px)", size) && (size[0] > 0) && (size[1] > 0))
      {
         edit("cell", [&] { a->cell->width = size[0], a->cell->height = size[1]; });
      }
      float origin[2] = {static_cast<float>(a->cell->origin.x), static_cast<float>(a->cell->origin.y)};
      if (ImGui::InputFloat2("Origin (px)", origin, "%.0f"))
      {
         edit("cell origin", [&] { a->cell->origin = {origin[0], origin[1]}; });
      }
   }

   ImGui::SeparatorText("Cycle tools");
   auto commandButton = [this](const char* label, const char* commandName)
   {
      for (const Command& c : _commands)
      {
         if (c.name == commandName)
         {
            if (ImGui::Button(label, {-1, 0}) && c.isEnabled())
            {
               c.run();
            }
            if (ImGui::IsItemHovered() && !c.shortcutLabel.empty())
            {
               ImGui::SetTooltip("%s  (%s)", c.name.c_str(), c.shortcutLabel.c_str());
            }
         }
      }
   };
   commandButton("Mirror 1st half into 2nd", "Build second half from first half (mirrored)");
   commandButton("Mirror this pose", "Mirror pose (swap front and back limbs)");
   commandButton("Close the loop", "Close the loop (key frame 0 at the end)");
   commandButton("Insert frame", "Insert a frame here");
   commandButton("Delete frame", "Delete this frame");
   commandButton("Reverse", "Reverse animation");
   commandButton("Duplicate", "Duplicate animation");
   if (ImGui::Button("Delete animation", {-1, 0}))
   {
      const int index = _animationIndex;
      edit("delete animation", [&] { _project->spine.animations.erase(_project->spine.animations.begin() + index); });
      selectAnimation(std::min(index, static_cast<int>(_project->spine.animations.size()) - 1));
   }
   ImGui::End();
}

void Editor::drawNewCyclePopup()
{
   static char name[128] = "walk";
   static int frames = defaultCycleFrames;
   static int fps = defaultCycleFps;
   static int start = 0;
   static bool mirrorLater = true;
   if (_newCycleRequested)
   {
      ImGui::OpenPopup("New cycle");
      _newCycleRequested = false;
   }
   if (!ImGui::BeginPopupModal("New cycle", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   ImGui::InputText("Name", name, sizeof(name));
   ImGui::InputInt("Frames", &frames);
   frames = std::clamp(frames, 1, 240);
   ImGui::InputInt("Frames per second", &fps);
   fps = std::clamp(fps, 1, 60);
   ImGui::TextDisabled("%d ms per frame, %.2f s per cycle", 1000 / fps, frames / static_cast<double>(fps));
   std::string starts = "Setup pose";
   starts.push_back('\0');
   starts += "Current pose";
   starts.push_back('\0');
   for (const SavedPose& p : _project->poses)
   {
      starts += "Pose: " + p.name;
      starts.push_back('\0');
   }
   starts.push_back('\0');
   ImGui::Combo("Start from", &start, starts.c_str());
   ImGui::Checkbox("Two-step cycle (walk, run): key the first half, then mirror it", &mirrorLater);
   ImGui::TextWrapped("The start pose is keyed on frame 0 and on the loop end, so the cycle already loops. Pose the in-between frames, then use "
                      "\"Mirror 1st half into 2nd\" (Ctrl+M) for two-step cycles.");
   if (ImGui::Button("Create", {120, 0}))
   {
      Pose startPose = setupPose(rig());
      if (start == 1)
      {
         startPose = pose();
      }
      else if (start >= 2)
      {
         startPose = _project->poses[start - 2].pose;
      }
      const std::string cycleName = name;
      edit("new cycle",
           [&]
           {
              Animation cycle = newCycle(cycleName, frames, 1000.0 / fps);
              keyPose(rig(), cycle, 0, startPose, KeyScope::Everything);
              closeLoop(rig(), cycle);
              _project->spine.animations.push_back(cycle);
           });
      selectAnimation(static_cast<int>(_project->spine.animations.size()) - 1);
      if (mirrorLater)
      {
         showStatus("Pose frames 0 to " + std::to_string(frames / 2 - 1) + ", then press Ctrl+M to build the second half");
      }
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ImGui::Button("Cancel", {120, 0}))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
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
   ImGui::InputText("Path", _openPath, sizeof(_openPath));
   if (ImGui::Button("Open"))
   {
      openProject(_openPath);
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ImGui::Button("Cancel"))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

void Editor::drawStatusBar()
{
   const ImGuiViewport* vp = ImGui::GetMainViewport();
   const float height = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - height});
   ImGui::SetNextWindowSize({vp->WorkSize.x, height});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 2});
   ImGui::Begin("##status", nullptr, flags);
   ImGui::PopStyleVar();
   if (hasProject())
   {
      const Animation* a = animation();
      const char* toolName = (tool == PoseTool::Pose) ? "Pose" : (tool == PoseTool::Move) ? "Move" : "Chain";
      ImGui::Text("%s  frame %d/%d  |  tool: %s  |  auto key %s%s  |  Ctrl+K: all commands", (a != nullptr) ? a->name.c_str() : "setup pose", _frame,
                  (a != nullptr) ? a->frameCount : 0, toolName, autoKey ? "on" : "off", hasUnkeyedChanges() ? " (unkeyed changes)" : "");
      ImGui::SameLine();
   }
   const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - _statusTime).count();
   if (!_status.empty() && (age < statusSeconds))
   {
      ImGui::TextColored({1.0f, 0.85f, 0.4f, 1.0f}, "   %s", _status.c_str());
   }
   ImGui::End();
}
