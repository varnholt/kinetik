#include "editor/editor.h"

#include "core/cycle_tools.h"
#include "core/slider_edits.h"
#include "editor/act_out_panel.h"
#include "editor/animations_panel.h"
#include "editor/auto_rig_dialog.h"
#include "editor/command_palette.h"
#include "editor/copy_animations_dialog.h"
#include "editor/curve_panel.h"
#include "editor/editor_plugins.h"
#include "editor/event_popup.h"
#include "editor/example_gallery.h"
#include "editor/export_dialog.h"
#include "editor/export_task.h"
#include "editor/guide_card.h"
#include "editor/guide_gallery.h"
#include "editor/live_camera_panel.h"
#include "editor/live_link_panel.h"
#include "editor/main_toolbar.h"
#include "editor/motion_from_video_dialog.h"
#include "editor/new_cycle_dialog.h"
#include "editor/pixel_panel.h"
#include "editor/plugins_panel.h"
#include "editor/pose_library_panel.h"
#include "editor/preferences_dialog.h"
#include "editor/preview_panel.h"
#include "editor/properties_panel.h"
#include "editor/rig_panel.h"
#include "editor/skins_panel.h"
#include "editor/timeline_panel.h"
#include "editor/viewport_panel.h"

Editor::Editor(std::filesystem::path settingsFolder)
    : _currentFrame(std::make_unique<RenderedFrame>()),
      _toolbar(std::make_unique<MainToolbar>()),
      _exportTask(std::make_unique<ExportTask>()),
      _settingsFolder(std::move(settingsFolder))
{
   addBuiltInPanels();
   _userSettings = loadUserSettings(_settingsFolder);
   forgetMissingRecentFiles();
   _exampleGallery = std::make_unique<ExampleGallery>(findExamples(defaultExampleFolders()));
   registerCommands();
   registerImporters();
   buildMainMenu();
   _plugins = std::make_unique<EditorPlugins>(*this);
}

Editor::~Editor() = default;

// In drawing order: panels drawn earlier come first in their dock's tabs.
void Editor::addBuiltInPanels()
{
   _animationsPanel = addBuiltInPanel<AnimationsPanel>();
   addBuiltInPanel<PoseLibraryPanel>();
   _skinsPanel = addBuiltInPanel<SkinsPanel>();
   _viewportPanel = addBuiltInPanel<ViewportPanel>();
   _pixelPanel = addBuiltInPanel<PixelPanel>();
   _previewPanel = addBuiltInPanel<PreviewPanel>();
   addBuiltInPanel<TimelinePanel>();
   _curvePanel = addBuiltInPanel<CurvePanel>();
   addBuiltInPanel<PropertiesPanel>();
   _eventPopup = addBuiltInPanel<EventPopup>();
   _rigPanel = addBuiltInPanel<RigPanel>();
   _exportDialog = addBuiltInPanel<ExportDialog>();
   addBuiltInPanel<PluginsPanel>();
   _preferencesDialog = addBuiltInPanel<PreferencesDialog>();
   _motionFromVideoDialog = addBuiltInPanel<MotionFromVideoDialog>();
   _copyAnimationsDialog = addBuiltInPanel<CopyAnimationsDialog>();
   _autoRigDialog = addBuiltInPanel<AutoRigDialog>();
   _commandPalette = addBuiltInPanel<CommandPalette>();
   _newCycleDialog = addBuiltInPanel<NewCycleDialog>();
   _liveLinkPanel = addBuiltInPanel<LiveLinkPanel>();
   _actOutPanel = addBuiltInPanel<ActOutPanel>();
   _liveCameraPanel = addBuiltInPanel<LiveCameraPanel>();
   _guideGallery = addBuiltInPanel<GuideGallery>();
   _guideCard = addBuiltInPanel<GuideCard>();
}

void Editor::addPanel(std::unique_ptr<Panel> panel)
{
   _panels.push_back(std::move(panel));
}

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

int Editor::shownSkin() const
{
   return _project->spine.rig.findSkin(_shownSkinName).value_or(defaultSkin);
}

void Editor::showSkin(int skin)
{
   _shownSkinName = rig().skinName(skin);
   _project->settings.shownSkin = (skin == defaultSkin) ? std::string() : _shownSkinName;
   _frameCache.clear();
   invalidateRenders();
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
         b.shear = newPose.bones[bone].shear;
      }
      documentChanged();
      return;
   }
   if (!isAutoKeyOn)
   {
      showUnkeyedPose(newPose);
      return;
   }
   for (int bone : changedBones)
   {
      keyBone(rig(), *a, _frame, bone, newPose.bones[bone]);
   }
   documentChanged();
}

void Editor::showUnkeyedPose(const Pose& newPose)
{
   _pendingPose = newPose;
   invalidateCurrentFrame();
}

void Editor::dropUnkeyedPose()
{
   _pendingPose.reset();
   invalidateCurrentFrame();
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
      invalidateCurrentFrame();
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

void Editor::setIkWidth(int constraint, WidthMode width)
{
   edit("change IK", [&] { _project->spine.rig.ikConstraints[constraint].width = width; });
}

void Editor::setBoneTransformMode(int bone, TransformMode mode)
{
   edit("change what " + _project->spine.rig.bones[bone].name + " inherits", [&] { _project->spine.rig.bones[bone].transform = mode; });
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
   edit(
      "rename animation",
      [&]
      {
         for (SliderConstraintData& slider : _project->spine.rig.sliders)
         {
            if (slider.animation == _project->spine.animations[index].name)
            {
               slider.animation = name;
            }
         }
         _project->spine.animations[index].name = name;
      }
   );
}

void Editor::deleteAnimation(int index)
{
   const std::string name = _project->spine.animations[index].name;
   edit(
      "delete animation",
      [&]
      {
         removeSlidersOf(*_project, name);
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

void Editor::openLiveCamera()
{
   if (hasProject())
   {
      _liveCameraPanel->open();
   }
}

void Editor::openCopyAnimations(const std::filesystem::path& character)
{
   if (hasProject())
   {
      _copyAnimationsDialog->open(character);
   }
}

void Editor::openPreferences()
{
   _preferencesDialog->open();
}

void Editor::openExportDialog()
{
   if (hasProject())
   {
      _exportDialog->open();
   }
}

void Editor::drawFrame()
{
   watchFiles();
   updateExport();
   followPixelOutput();
   handleShortcuts();
   advancePlayback();
   _mainMenu.draw(*this);
   _toolbar->draw(*this);
   drawDockspace();

   if (!hasProject())
   {
      drawWelcome();
   }
   _plugins->followProject();
   // By index: turning a plugin on in the Plugins panel may add a panel while they are drawn.
   for (size_t i = 0; i < _panels.size(); ++i)
   {
      Panel& panel = *_panels[i];
      if (hasProject() || !panel.needsProject())
      {
         focusTabBeforeDrawing(panel);
         panel.draw(*this);
         forgetTabOnceShown(panel);
      }
   }
   drawOpenPopup();
   drawRigPathPopup();
   endSettingsWidgets("change settings");  // a field still held when its dialog closed
   drawUnsavedChangesPopup();
   drawStatusBar();
   if (hasProject())
   {
      fillFrameCache();
   }
}
