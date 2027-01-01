#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "core/key_edits.h"
#include "core/project.h"
#include "editor/commands.h"
#include "editor/editor_state.h"
#include "editor/history.h"
#include "editor/importers.h"
#include "editor/main_menu.h"
#include "editor/panel.h"
#include "editor/reference_sheet.h"
#include "editor/sound_output.h"
#include "editor/status_log.h"
#include "editor/texture.h"
#include "editor/user_settings.h"
#include "io/examples.h"

class ViewportPanel;
class CurvePanel;
class SkinsPanel;
class PreviewPanel;
class PixelPanel;
class AnimationsPanel;
class MainToolbar;
class ExportDialog;
class PreferencesDialog;
class ExportTask;
struct ExportReport;
class CommandPalette;
class NewCycleDialog;
class EventPopup;
class MotionFromVideoDialog;
class CopyAnimationsDialog;
class AutoRigDialog;
struct AutoRigPlan;
class RigPanel;
class LiveLinkPanel;
class ActOutPanel;
class LiveCameraPanel;
class EditorPlugins;
class ExampleGallery;
class GuideCard;
class GuideGallery;

namespace guides
{
struct Guide;
}

// A rendered frame: the large art and its sprite, as images and textures.
struct RenderedFrame
{
   Image large;
   Image sprite;
   Texture largeTexture{Texture::Filter::Smooth};
   Texture spriteTexture{Texture::Filter::Pixelated};
};

// What the artist answers when unsaved changes would be lost.
enum class UnsavedChangesAnswer
{
   Save,
   Discard,
   Cancel
};

class Editor
{
public:
   // `settingsFolder` holds the user settings, with the recent files; empty: the working folder.
   explicit Editor(std::filesystem::path settingsFolder = {});
   ~Editor();

   void openProject(const std::filesystem::path& path);
   // The sample characters that ship with Kinetik.
   const std::vector<Example>& examples() const;
   // Opens an example without changing it: the first save asks where to keep a copy of it.
   void openExample(const Example& example);
   // The open character has no place of its own on disk yet (new, or an example): saving asks for one.
   bool needsSaveLocation() const;
   // Files dropped onto the window: PNGs and folders of them become parts, anything else opens.
   void openDroppedFiles(const std::vector<std::filesystem::path>& files);
   // Brings a file in with the importer for its kind (see importers()), else opens it as a project.
   void openFile(const std::filesystem::path& path);
   // What the editor can bring in, by kind of file; add to it to read a new kind.
   ImporterRegistry& importers()
   {
      return _importers;
   }
   void choosePathToOpen();

   // Brings the layers of a drawing in as parts: into the open project, else into the project
   // next to the drawing, which is started if there is none.
   void importLayeredFile(const std::filesystem::path& path);
   void chooseLayeredFileToImport();
   void saveProject();
   // Saves without a message; a project that has no place yet gets one as Save gives it. The
   // browser page saves this way while the artist works, so the work is still there after a reload.
   void saveQuietly();
   // Exports every animation with the last settings, on a thread of its own unless a script
   // format is chosen; the status bar shows how far it got.
   void exportAll();
   // Exports the animations of these names, like exportAll.
   void exportOnly(const std::set<std::string>& animationNames);
   bool isExporting() const;
   // How many exports ran to their end since the editor started.
   int finishedExports() const
   {
      return _finishedExports;
   }
   void cancelExport();
   // Takes the report of a finished export; called once per frame.
   void updateExport();
   // Opens the pixel preview when pixel art is chosen for the project; called once per frame.
   void followPixelOutput();
   // A progress bar with a Cancel button while an export runs.
   void drawExportProgress();
   const std::string& statusMessage() const
   {
      return _status;
   }
   const StatusLog& statusLog() const
   {
      return _statusLog;
   }
   const std::vector<std::string>& recentFiles() const
   {
      return _userSettings.recentFiles;
   }
   void clearRecentFiles();
   // Where the user settings and the recent files are kept.
   const std::filesystem::path& settingsFolder() const
   {
      return _settingsFolder;
   }
   void drawFrame();
   std::function<Image()> captureWindow;
   std::string windowTitle() const;
   // The open project differs from its files.
   bool hasUnsavedChanges() const
   {
      return hasProject() && (_revision != _savedRevision);
   }
   // Runs `closing`, which closes or replaces the open project, at once when nothing is unsaved;
   // otherwise asks Save, Discard or Cancel first, and runs it unless the answer is Cancel.
   void closeProjectThen(std::function<void()> closing);
   bool isAskingAboutUnsavedChanges() const
   {
      return static_cast<bool>(_afterUnsavedChanges);
   }
   void answerUnsavedChanges(UnsavedChangesAnswer answer);

   // What the editor remembers between sessions; call saveUserSettings() after changing it.
   const UserSettings& userSettings() const
   {
      return _userSettings;
   }
   UserSettings& userSettings()
   {
      return _userSettings;
   }
   void saveUserSettings() const;
   // How the editor looks; setting it keeps it in the user settings at once.
   const Appearance& appearance() const
   {
      return _userSettings.appearance;
   }
   void setAppearance(const Appearance& appearance);

   // --- document (document.cpp) ------------------------------------------------------------------
   bool hasProject() const
   {
      return _project.has_value();
   }

   Project& project()
   {
      return *_project;
   }

   const Rig& rig() const
   {
      return _project->spine.rig;
   }

   Animation* animation();
   int animationIndex() const
   {
      return _animationIndex;
   }

   void selectAnimation(int index);  // -1: setup pose
   CellLayout cell();

   int frame() const
   {
      return _frame;
   }

   void setFrame(int frame);
   void stepFrame(int delta);

   int selectedBone() const
   {
      return _selectedBone;
   }

   void selectBone(int bone);

   // The skin on the stage and in the previews; exports write it unless they write every skin.
   int shownSkin() const;
   void showSkin(int skin);

   // The pose on screen: unkeyed edits, or the animation at the current frame, or the setup.
   const Pose& pose();
   bool hasUnkeyedChanges() const
   {
      return _pendingPose.has_value();
   }

   // The pose drawn on the stage: pose(), with the sway of swaying bones (follow-through) while
   // the animation shows its keys.
   const Pose& shownPose();
   // Every frame of the animation with its sway, as exports render it; empty when nothing sways.
   const std::vector<Pose>& swayedFrames();

   // --- editing ----------------------------------------------------------------------------------
   // Records an undo step; call once at the start of a gesture or command.
   void beginEdit(const std::string& label);

   // Applies a changed pose: keys it (auto key), keeps it unkeyed, or edits the setup pose.
   void applyPose(const Pose& pose, const std::vector<int>& changedBones);
   // Shows `pose` on the stage without keying it, like a change with auto key off: K keys it.
   void showUnkeyedPose(const Pose& pose);
   // Drops unkeyed changes: the stage shows the keys again.
   void dropUnkeyedPose();
   void setAttachment(int slot, const AttachmentName& name);

   // The sequence picture `slot` shows (as the shown skin has it), or null.
   const RegionAttachment* shownSequence(int slot);
   // The sequence key in effect at the current frame for `slot`'s shown sequence picture: the
   // key at or before it, else holding the image shown.
   SequenceKey currentSequenceKey(int slot);
   // Animating: keys `key` on the current frame. In Rig mode: makes `key.index` the image shown
   // without animation.
   void setSequenceKey(int slot, const SequenceKey& key);
   // Turns pictures of a part into one sequence picture; false, with the reason in the status bar,
   // when they cannot be one.
   bool makeSequence(int slot, const std::vector<std::string>& pictures);
   // Adds a part that plays numbered PNG files (or those of folders) as one sequence.
   bool addSequencePart(const std::vector<std::filesystem::path>& files, Vec2 centre);
   void chooseSequenceImages();
   // How `slot`'s shown sequence starts in every animation, when it is the same in all.
   std::optional<SequenceKey> sequenceStart(int slot);
   void setSequenceStart(int slot, const SequenceKey& key);
   // Keys an IK change like a pose change: on this frame (auto key), unkeyed (press K), or the setup.
   void setIkValue(int constraint, const IkValue& value);

   // Spine's uniform switch belongs to the rig, not to a frame: it is never keyed.
   void setIkWidth(int constraint, WidthMode width);

   // What a bone takes from its parent (rotation, scale, mirroring) belongs to the rig: never keyed.
   void setBoneTransformMode(int bone, TransformMode mode);

   // The IK constraint of the selected bone (its target or a bone of its chain), or -1.
   int selectedIkConstraint() const;
   bool canFlipSelectedBend() const;
   void flipSelectedBend();
   void keyCurrentPose();

   // --- slots, events and hitboxes (slot_commands.cpp) -------------------------------------------
   // Keys a slot colour like a pose change: on this frame (auto key), unkeyed, or the setup.
   void setSlotColor(int slot, const Color& color);
   // The same without an undo step, for a colour picker that recorded one with beginEdit.
   void applySlotColor(int slot, const Color& color);
   // Keys a slot's tint black (the colour its black pixels take; RGB) the same way, without an
   // undo step. In an animation the light colour is keyed on the same frame, as Spine keys both.
   void applySlotDarkColor(int slot, const Color& color);
   // Turns a slot's tint black on (black: no change yet) or off; off drops its tint black keys.
   void setSlotTintBlack(int slot, bool isOn);
   // How the slot's part is laid over the parts behind it (part of the rig, not keyed).
   void setSlotBlend(int slot, BlendMode blend);
   // Keys the draw order on this frame, or makes it the setup order (that renumbers the slots).
   void setDrawOrder(const DrawOrder& order);
   // Moves the selected bone's slots in the draw order shown on this frame.
   void moveSelectedInDrawOrder(DrawStep step);
   bool hasSelectedSlots() const;
   // Fires `name` on `frame` with `value`; a new name becomes a new event of the rig.
   void setEvent(int frame, const std::string& name, const EventValue& value);
   void removeEvent(int event, int frame);
   // --- sounds of events (sound_commands.cpp) ----------------------------------------------------
   // Where sounds play; without one (agents, tests, recordings, the browser page) all is silent.
   void setSoundOutput(std::unique_ptr<SoundOutput> output);
   bool canPlaySounds() const;
   void setSoundSettings(const SoundSettings& settings);
   // Adds a sound file to the character: the name events use for it, or why it cannot be used.
   std::expected<std::string, std::string> takeInSound(const std::filesystem::path& file);
   // The sound `event` plays on all its keys; empty: none.
   void setEventSound(const std::string& event, const std::string& sound);
   // Plays one sound now, as an event with `value` would.
   void playSound(const std::string& sound, const EventValue& value);

   // Opens the small editor for the event on `frame`; `event` -1 adds a new one.
   void openEventPopup(int frame, int event = -1);
   void addHitboxToSelectedBone();
   void removeHitbox(int slot, const std::string& name);
   // Changes a hitbox's corners while it is dragged; the drag records its undo step (beginEdit).
   void setHitboxCorners(int slot, const std::string& name, const std::vector<Vec2>& corners);

   // --- masks (mask_commands.cpp) ------------------------------------------------------------------
   // Adds a mask around the picture of `bone`; returns its slot.
   int addMaskToBone(int bone);
   void removeMask(int slot, const std::string& name);
   bool renameMask(int slot, const std::string& name, const std::string& newName);
   // Chooses the parts a mask cuts, from `first` to `last` in the setup draw order; returns the
   // mask's slot, which moves behind them.
   int setMaskedParts(int slot, const std::string& name, int first, int last);
   // The whole outline in rig space of the setup pose, as one undo step.
   void setMaskCorners(int slot, const std::string& name, const std::vector<Vec2>& corners);
   // Corner changes in rig space on the pose shown; the undo step is the caller's (beginEdit).
   void moveMaskCorner(int slot, const std::string& name, int corner, Vec2 to);
   void insertMaskCorner(int slot, const std::string& name, int cornerBefore, Vec2 at);
   void removeMaskCorner(int slot, const std::string& name, int corner);

   // --- transform constraints (transform_commands.cpp) -------------------------------------------
   // Keys a transform constraint's mixes like a pose change: on this frame (auto key), unkeyed
   // (press K), or the setup.
   // Sliders (slider_commands.cpp): where one stands and how much of it shows, keyed like a pose.
   void setSliderValue(int slider, const SliderValue& value);
   void dragSlider(int slider, const SliderValue& value);  // goes on with the undo step setSliderValue began
   void setSlider(int slider, const SliderConstraintData& data);
   int addSliderFor(const std::string& animation);
   void deleteSlider(int slider);

   void setTransformMix(int constraint, const TransformMix& mix);
   // Changes what a transform constraint copies and how (mode, offsets): a rig change, never keyed.
   void setTransformConstraint(int constraint, const TransformConstraintData& data);
   // Makes the selected bone copy `target`'s rotation, position, scale and shear. It stays where it
   // is and follows the target's changes from there.
   void copyTransformToSelectedBone(int target);
   void stopCopyingTransform(int constraint);
   // The transform constraint that moves the selected bone, or -1.
   int selectedTransformConstraint() const;
   // True if the selected bone can copy `target`: another bone that is not below it.
   bool canSelectedBoneCopy(int target) const;

   // --- paths (path_commands.cpp) ---------------------------------------------------------------
   // Keys a path constraint's position, spacing or mixes like a pose change: on this frame (auto
   // key), unkeyed (press K), or the setup. Without an undo step, for a slider that recorded one
   // with beginEdit.
   void applyPathValue(int constraint, const PathValue& value);
   // The path constraint that moves the selected bone, or -1.
   int selectedPathConstraint() const;
   // The path picked last (its slot), which a chain follows; -1 when none is picked.
   int selectedPathSlot() const;
   void selectPath(int slot);
   // Makes the tail or rope that starts at the selected bone follow the picked path (or the
   // only one there is), with Spine's usual settings for chains.
   void followPathWithSelectedChain();
   void stopFollowingPath(int constraint);
   void endPathChainAtSelectedBone();

   // Runs `change` as one undoable step and refreshes everything that depends on the document.
   void edit(const std::string& label, const std::function<void()>& change);
   // Runs `change`, which may make several edits, as one undoable step.
   void editAsOne(const std::string& label, const std::function<void()>& change);
   void documentChanged();
   // Like edit(), for the mix preview's setups: undoable and saved, but no frame changes, so
   // nothing is rendered again.
   void editMixes(const std::string& label, const std::function<void()>& change);
   // The project differs from the saved file, but nothing visible in the frames changed.
   void markUnsaved();
   // Runs `change` to the project settings (pixel conversion, export, reference sheet) as one
   // undoable step, and marks the project unsaved.
   void editSettings(const std::string& label, const std::function<void()>& change);
   // Widgets that change the project settings in place sit between these two. Each change becomes
   // one undoable step once no widget is held, so typing a name or dragging a slider is one step.
   void beginSettingsWidgets();
   void endSettingsWidgets(const std::string& label);
   // Counts every change to the project, saved or not; the live link sends it on when it moves.
   uint64_t revision() const
   {
      return _revision;
   }

   void undo();
   void redo();
   bool canUndo() const
   {
      return _history.canUndo();
   }

   bool canRedo() const
   {
      return _history.canRedo();
   }

   const std::string& nextUndoLabel() const
   {
      return _history.nextUndoLabel();
   }

   void renameAnimation(int index, const std::string& name);
   void deleteAnimation(int index);

   bool isAutoKeyOn = true;
   PoseTool tool = PoseTool::Pose;
   ViewOptions view;
   std::optional<Pose> clipboardPose;
   // Keys picked in the dopesheet, and keys copied from it.
   KeySelection selectedKeys;
   std::optional<KeyClipboard> clipboardKeys;

   // --- playback (playback.cpp) ------------------------------------------------------------------
   bool isPlaying() const
   {
      return _isPlaying;
   }

   void togglePlay();

   // --- rendering (frame_cache.cpp) --------------------------------------------------------------
   // The frame on screen. While the pose keeps changing (a drag) and a full render is slow, a
   // quick one at a fraction of the size stands in; the full one follows when the changes stop.
   RenderedFrame& currentFrame();
   // Size of the large art of the current cell, in large-art pixels, also while a quick render stands in.
   ImVec2 largeArtSize();
   // A cached frame of the current animation, or null while it is still being rendered. Asking
   // for a frame queues it: frames are rendered when asked for, nearest to the playhead first.
   RenderedFrame* cachedFrame(int frame);
   // True while the shown pose has changed in the last moments, e.g. during a drag: previews
   // then render quick drafts and wait with costly work until the changes stop.
   bool isChanging() const;
   ReferenceSheet& reference()
   {
      return _reference;
   }

   const ReferenceAnimation* referenceAnimation();
   void reloadReference();
   // The reference frame shown at the current frame (it loops on its own length).
   Texture* referenceTexture(int* index = nullptr);

   // --- commands (editor_commands.cpp) and messages (status_bar.cpp) -----------------------------
   const std::vector<Command>& commands() const
   {
      return _commands;
   }

   // Adds a command to the palette and, with a chord, to the shortcuts. It runs only in `context`
   // and while `isEnabled` says so. Shortcuts run the first enabled command on a chord, so a command
   // that `goesBefore` another on the same chord is added before it.
   void addCommand(
      std::string name,
      std::string shortcutLabel,
      ImGuiKeyChord chord,
      std::function<void()> run,
      std::function<bool()> isEnabled,
      CommandContext context = CommandContext::Everywhere,
      std::string goesBefore = {}
   );

   // The command with this name from the palette, or null.
   const Command* findCommand(std::string_view name) const;
   void runCommand(std::string_view name);

   // A message in the status bar that fades after a few seconds; an empty one clears it.
   void showStatus(const std::string& message);
   // An error in the status bar: it stays until dismissed or replaced.
   void showError(const std::string& message);
   void openNewCyclePopup();
   // Opens Motion from video; with a video, starts tracking it.
   void openMotionFromVideo(const std::filesystem::path& video = {});
   // Opens the live camera: the character copies the person in front of it.
   void openLiveCamera();
   // Opens Copy animations from another character; with a project, loads that character.
   void openCopyAnimations(const std::filesystem::path& character = {});
   // Opens Auto-rig: with a picture, for that picture; without, for the parts of the open project.
   void openAutoRig(const std::filesystem::path& picture = {});
   // Brings in and rigs what the Auto-rig dialog suggests, as one undoable step.
   void applyAutoRig(const AutoRigPlan& plan);

   // Opens "Show me how": the things people want to do, each with a guide.
   void openGuides();
   // Leads through a guide, on the character it needs: the open one, an example or a new one.
   void startGuide(const guides::Guide& guide);
   const GuideCard& guideCard() const
   {
      return *_guideCard;
   }

   void openCommandPalette(const std::string& query = {});
   void openExportDialog();
   void openPreferences();
   // Shows the Graph (curves) in the timeline's place, or the Timeline (keys) again.
   void toggleGraph();
   // Brings a panel's tab to the front of its dock, e.g. the tab the status bar talks about.
   void bringToFront(const char* windowName);
   PreviewPanel& previewPanel()
   {
      return *_previewPanel;
   }

   // Shown for projects that make pixel art; the artist can open or close it any time.
   PixelPanel& pixelPanel()
   {
      return *_pixelPanel;
   }

   // Adds a panel or dialog; it is drawn after the ones added before it.
   void addPanel(std::unique_ptr<Panel> panel);

   // Sends edits to running games; off until turned on.
   LiveLinkPanel& liveLinkPanel()
   {
      return *_liveLinkPanel;
   }

   // Acting out: drags while the animation plays become keys.
   ActOutPanel& actOutPanel()
   {
      return *_actOutPanel;
   }

   LiveCameraPanel& liveCameraPanel()
   {
      return *_liveCameraPanel;
   }

   const std::vector<std::unique_ptr<Panel>>& panels() const
   {
      return _panels;
   }

   // The plugins: scripts and add-ons from the plugin folders.
   EditorPlugins& plugins()
   {
      return *_plugins;
   }

   // The menu bar; add a command to a menu with mainMenu().addItem("Animation", "<command name>").
   MainMenu& mainMenu()
   {
      return _mainMenu;
   }

   // --- rig mode (rig_mode.cpp) ------------------------------------------------------------------
   // Rig mode builds the character itself: parts, pivots, bones, draw order, hands and feet. It
   // works on the setup pose; picking an animation leaves it.
   bool isRigMode() const
   {
      return _isRigMode;
   }

   void toggleRigMode();
   RigTool rigTool = RigTool::Arrange;

   // The part (slot) picked in Rig mode, or -1. Picking a part picks its bone too.
   int selectedPart() const
   {
      return _selectedPart;
   }

   void selectPart(int slot);

   // A change to the rig's structure as one undo step; IK targets follow their chains.
   void editRig(const std::string& label, const std::function<void()>& change);
   // The same within a gesture whose undo step `beginEdit` has recorded.
   void changeRig(const std::function<void()>& change);

   // --- meshes (mesh_commands.cpp) ---------------------------------------------------------------
   MeshSettings meshSettings;
   // The picture the picked part shows, or null. A part in a skin that shares the default skin's
   // mesh gives that mesh's owner, since that is what an edit changes.
   RegionAttachment* pickedPicture();
   bool canPickedPartBend();
   void makePickedPartBend();
   void makePickedPartRigid();
   void autoWeightPickedPart();
   // The bones the picked mesh follows: binding one (its weight starts at 0) and unbinding one
   // (its share goes to the other bones), each one undoable step.
   void bindBoneToPickedMesh(int bone);
   void unbindBoneFromPickedMesh(int bone);
   // Sets the weight of `bone` on `points` of the picked mesh as one undoable step; the other
   // bones share the rest.
   void setWeightOnPickedMesh(const std::vector<int>& points, int bone, double weight);
   // The bone the weight brush paints on the picked mesh: the chosen one if the mesh is bound to it,
   // else the part's own bone or the mesh's first bone.
   int brushBone();
   // The mesh tool's chosen points on the picked mesh; empty when they belong to another part.
   std::vector<int> selectedMeshPoints();
   void selectMeshPoints(std::vector<int> points);
   // Changes the picked part's mesh within a gesture whose undo step `beginEdit` has recorded;
   // deform keys and linked meshes follow.
   void changePickedMesh(const std::function<void(Mesh&)>& change);
   // Pushes the points of a mesh or path on the frame shown: keyed (auto key), unkeyed until K,
   // like a pose change. The drag that does it records the undo step (beginEdit).
   void pushPoints(const DeformTarget& target, const VertexOffsets& offsets);

   // Adds PNG files, and the PNGs in folders, as parts around `centre` (rig space).
   void addParts(const std::vector<std::filesystem::path>& files, Vec2 centre);
   void chooseImagesToAdd();
   // The middle of the sprite cell, in rig space: where parts go when nothing says otherwise.
   Vec2 stageMiddle();

   // Starts an empty character in Rig mode, without asking anything; the first save asks where
   // to keep it.
   void newCharacter();
   // Saves the project as `skeleton` (a Spine .json) and its project file next to it.
   void saveCharacterAs(const std::filesystem::path& skeleton);

private:
   static constexpr int noAnimation = -2;  // matches no animation index; -1 is the setup pose

   // Adds a built-in panel and keeps a typed pointer for the editor's own calls.
   template <class PanelType>
   PanelType* addBuiltInPanel()
   {
      auto panel = std::make_unique<PanelType>();
      PanelType* added = panel.get();
      addPanel(std::move(panel));
      return added;
   }

   bool isContextActive(CommandContext context) const;
   void forgetMissingRecentFiles();
   void addBuiltInPanels();
   void buildMainMenu();  // in editor_commands.cpp
   void registerCommands();
   void registerKeyCommands();   // the dopesheet's, in key_commands.cpp
   void registerMaskCommands();  // in mask_commands.cpp
   // Like editRig, for changes that renumber slots: the picked part and path stay picked.
   void editSlots(const std::string& label, const std::function<void()>& change);
   void registerSlotCommands();     // draw order, events and hitboxes, in slot_commands.cpp
   void registerPathCommands();     // in path_commands.cpp
   void registerImportCommands();   // in import_commands.cpp
   void registerImporters();        // in import_commands.cpp
   void registerRigCommands();      // Rig mode's, in rig_mode.cpp
   void fitCellToNewCharacter();    // in rig_mode.cpp
   void registerMeshCommands();     // in mesh_commands.cpp
   void registerSwayCommands();     // follow-through, in sway_commands.cpp
   void registerAutoRigCommands();  // in auto_rig_commands.cpp
   void registerActOutCommands();   // recording drags, in act_out_panel.cpp
   void registerGuideCommands();    // in guide_commands.cpp
   // Opens the project of an earlier import of `drawing`, or starts one; true when started.
   bool ensureProjectFor(const std::filesystem::path& drawing);
   void chooseCharacterLocation();
   // Writes the project where it is; false, with the reason shown, when that fails.
   bool writeProject();
   void drawRigPathPopup();
   const char* saveTitle() const;  // of the popup asking where to save
   void deleteSelectedRigItem();
   void toggleSelectedLimbEnd();
   void setProject(Project project);
   bool openProjectFor(const std::filesystem::path& drawing);
   void rememberLayerSourceTime();
   void updateFromChangedLayeredFile();
   void handleShortcuts();
   void advancePlayback();
   void playEventSounds(int frame);
   void stopSounds();
   void applySoundSettings();
   void registerSoundCommands();
   void fillFrameCache();
   void renderInto(RenderedFrame& rendered, const Pose& shownPose);
   void drawDockspace();
   void focusTabBeforeDrawing(const Panel& panel);
   void forgetTabOnceShown(const Panel& panel);
   void buildDefaultLayout(ImGuiID dockspace);
   float tabNamesWidth(DockPlace place) const;
   void drawOpenPopup();
   void drawUnsavedChangesPopup();
   void drawStatusBar();
   void drawWelcome();
   void drawRecentFileRow(const std::string& file, float width);
   void drawEditingState();
   void drawStatusMessage();
   void drawRecentMessages();
   void finishExport(const ExportReport& report, bool isCancelled);
   void rememberRecentFile(const std::string& file);
   // Copies the open example into a new folder named like `chosen` and goes on with the copy.
   void saveExampleCopy(const std::filesystem::path& chosen);
   void drawExamples(float width);
   void dropStaleFrameCache();
   void restoreSnapshot(DocumentSnapshot snapshot);
   SettingsSnapshot settingsSnapshot() const;
   void restoreSettings(SettingsSnapshot settings);
   // Marks the project unsaved after its settings changed from `before`, and draws again if the sprites change.
   void settingsChanged(const SettingsSnapshot& before);
   DocumentSnapshot snapshot(const std::string& label) const;
   void invalidateRenders();
   void invalidateCurrentFrame();
   void watchFiles();

   std::optional<Project> _project;
   int _animationIndex = -1;
   int _frame = 0;
   int _selectedBone = -1;
   std::string _shownSkinName = defaultSkinName;  // by name, so undoing a new skin falls back to the default
   std::optional<Pose> _pendingPose;
   Pose _shownPose;
   bool _isShownPoseValid = false;

   History _history;
   bool _isEditingAsOne = false;
   std::optional<SettingsSnapshot>
      _settingsBeforeWidgets;  // held while a settings widget is in use  // inside editAsOne: its edits record no undo steps of their own
   uint64_t _revision = 1;
   uint64_t _savedRevision = 1;
   uint64_t _renderRevision = 1;  // what the cached frames were rendered from

   bool _isPlaying = false;
   size_t _playIndex = 0;
   double _playAccumulatorMs = 0;
   double _endPauseMs = 0;  // time left on the last frame before a repeated once-only animation restarts
   std::chrono::steady_clock::time_point _lastWatch = std::chrono::steady_clock::now();
   std::filesystem::file_time_type _layerSourceTime;  // of the drawing the parts came from, when last imported

   std::unique_ptr<RenderedFrame> _currentFrame;
   bool _isCurrentFrameValid = false;
   bool _isCurrentFrameDraft = false;                  // a quick render at a fraction of the size, see currentFrame
   double _fullRenderMilliseconds = 0;                 // how long the last full render of the current frame took
   std::chrono::steady_clock::time_point _lastChange;  // of the shown pose, see isChanging
   std::set<int> _wantedFrames;                        // asked for but not cached yet
   std::map<int, std::unique_ptr<RenderedFrame>> _frameCache;
   uint64_t _frameCacheRevision = 0;
   int _frameCacheAnimation = noAnimation;
   std::vector<Pose> _swayedFrames;
   uint64_t _swayedRevision = 0;
   int _swayedAnimation = noAnimation;

   ReferenceSheet _reference;
   std::string _referenceTexturesOf;
   std::map<int, Texture> _referenceTextures;

   std::vector<Command> _commands;
   MainMenu _mainMenu;
   ImporterRegistry _importers;
   std::string _status;
   StatusLog _statusLog;
   bool _openRequested = false;
   std::function<void()> _afterUnsavedChanges;  // waits for the answer about unsaved changes
   bool _isUnsavedChangesPopupRequested = false;
   char _openPath[1024] = {};
   std::filesystem::path _settingsFolder;
   UserSettings _userSettings;
   std::unique_ptr<SoundOutput> _soundOutput;
   bool _layoutResetRequested = false;
   static constexpr int framesToBringTabToFront = 60;
   std::map<std::string, int> _tabsToBringToFront;  // window name -> frames left to try

   bool _isRigMode = false;
   bool _isUntitled = false;  // a new character that has no place on disk yet
   std::unique_ptr<ExampleGallery> _exampleGallery;
   std::optional<Example> _openExample;  // the example open unchanged from its shipped files
   int _animationBeforeRig = -1;
   bool _doesCellFollowRig = false;  // nobody chose the sprite cell by hand when Rig mode was turned on
   int _selectedPart = -1;
   int _selectedPathSlot = -1;
   enum class RigPathRequest
   {
      None,
      SaveCharacter,
      AddImages,
      AddSequence
   };
   RigPathRequest _rigPathRequest = RigPathRequest::None;
   char _rigPath[1024] = {};

   std::unique_ptr<MainToolbar> _toolbar;
   std::unique_ptr<ExportTask> _exportTask;
   int _finishedExports = 0;
   std::vector<std::unique_ptr<Panel>> _panels;  // in drawing order
   // The built-in panels and dialogs the editor itself calls; owned by _panels.
   AnimationsPanel* _animationsPanel = nullptr;
   SkinsPanel* _skinsPanel = nullptr;
   ViewportPanel* _viewportPanel = nullptr;
   PreviewPanel* _previewPanel = nullptr;
   PixelPanel* _pixelPanel = nullptr;
   bool _wasPixelArtChosen = true;  // whether the project asked for pixel art in the last frame
   CurvePanel* _curvePanel = nullptr;
   EventPopup* _eventPopup = nullptr;
   RigPanel* _rigPanel = nullptr;
   ExportDialog* _exportDialog = nullptr;
   PreferencesDialog* _preferencesDialog = nullptr;
   MotionFromVideoDialog* _motionFromVideoDialog = nullptr;
   CopyAnimationsDialog* _copyAnimationsDialog = nullptr;
   AutoRigDialog* _autoRigDialog = nullptr;
   CommandPalette* _commandPalette = nullptr;
   NewCycleDialog* _newCycleDialog = nullptr;
   LiveLinkPanel* _liveLinkPanel = nullptr;
   ActOutPanel* _actOutPanel = nullptr;
   LiveCameraPanel* _liveCameraPanel = nullptr;
   GuideGallery* _guideGallery = nullptr;
   GuideCard* _guideCard = nullptr;
   std::unique_ptr<EditorPlugins> _plugins;  // last, so plugins go before what they registered into
};
