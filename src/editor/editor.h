#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "core/project.h"
#include "editor/editor_state.h"
#include "editor/history.h"
#include "editor/reference_sheet.h"
#include "editor/texture.h"

class ViewportPanel;
class TimelinePanel;
class PixelPanel;
class PropertiesPanel;
class PoseLibraryPanel;
class AnimationsPanel;
class MainToolbar;
class ExportDialog;
class CommandPalette;

struct Command
{
   std::string name;
   std::string shortcutLabel;
   ImGuiKeyChord chord = 0;
   std::function<void()> run;
   std::function<bool()> isEnabled;
};

// A rendered frame: the large art and its sprite, as images and textures.
struct RenderedFrame
{
   Image large;
   Image sprite;
   Texture largeTexture{Texture::Filter::Smooth};
   Texture spriteTexture{Texture::Filter::Pixelated};
};

class Editor
{
public:
   Editor();
   ~Editor();

   void openProject(const std::filesystem::path& path);
   void choosePathToOpen();
   void saveProject();
   void exportAll();
   const std::vector<std::string>& recentFiles() const
   {
      return _recentFiles;
   }
   void drawFrame();
   std::string windowTitle() const;

   // --- document ---------------------------------------------------------------------------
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

   // The pose on screen: unkeyed edits, or the animation at the current frame, or the setup.
   const Pose& pose();
   bool hasUnkeyedChanges() const
   {
      return _pendingPose.has_value();
   }

   // --- editing ----------------------------------------------------------------------------
   // Records an undo step; call once at the start of a gesture or command.
   void beginEdit(const std::string& label);

   // Applies a changed pose: keys it (auto key), keeps it unkeyed, or edits the setup pose.
   void applyPose(const Pose& pose, const std::vector<int>& changedBones);
   void setAttachment(int slot, const AttachmentName& name);
   void setIkValue(int constraint, const IkValue& value);
   void keyCurrentPose();

   // Runs `change` as one undoable step and refreshes everything that depends on the document.
   void edit(const std::string& label, const std::function<void()>& change);
   void documentChanged();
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

   bool autoKey = true;
   PoseTool tool = PoseTool::Pose;
   ViewOptions view;
   std::optional<Pose> clipboardPose;

   // --- playback ---------------------------------------------------------------------------
   bool isPlaying() const
   {
      return _playing;
   }

   void togglePlay();

   // --- rendering --------------------------------------------------------------------------
   RenderedFrame& current();
   // A cached frame of the current animation, or null while it is still being rendered.
   RenderedFrame* cachedFrame(int frame);
   ReferenceSheet& reference()
   {
      return _reference;
   }

   const ReferenceAnimation* referenceAnimation();
   void reloadReference();
   // The reference frame shown at the current frame (it loops on its own length).
   Texture* referenceTexture(int* index = nullptr);

   // --- commands and messages --------------------------------------------------------------
   const std::vector<Command>& commands() const
   {
      return _commands;
   }

   // The command with this name from the palette, or null.
   const Command* findCommand(std::string_view name) const;
   void runCommand(std::string_view name);

   void showStatus(const std::string& message);
   void openNewCyclePopup()
   {
      _newCycleRequested = true;
   }

   void openCommandPalette(const std::string& query = {});
   void openExportDialog();

private:
   void registerCommands();
   void handleShortcuts();
   void advancePlayback();
   void fillFrameCache();
   void renderInto(RenderedFrame& rendered, const Pose& shownPose);
   void drawMenuBar();
   void drawMenuItem(std::string_view commandName);
   void drawDockspace();
   void buildDefaultLayout(ImGuiID dockspace);
   void drawNewCyclePopup();
   void drawOpenPopup();
   void drawStatusBar();
   void drawWelcome();
   void restoreSnapshot(DocumentSnapshot snapshot);
   DocumentSnapshot snapshot(const std::string& label) const;
   void invalidateRenders();
   void watchFiles();

   std::optional<Project> _project;
   int _animationIndex = -1;
   int _frame = 0;
   int _selectedBone = -1;
   std::optional<Pose> _pendingPose;
   Pose _shownPose;
   bool _shownPoseValid = false;

   History _history;
   uint64_t _revision = 1;
   uint64_t _savedRevision = 1;

   bool _playing = false;
   size_t _playIndex = 0;
   double _playAccumulatorMs = 0;
   double _endPauseMs = 0;  // time left on the last frame before a repeated once-only animation restarts
   std::chrono::steady_clock::time_point _lastTick = std::chrono::steady_clock::now();
   std::chrono::steady_clock::time_point _lastWatch = std::chrono::steady_clock::now();

   std::unique_ptr<RenderedFrame> _current;
   bool _currentValid = false;
   std::map<int, std::unique_ptr<RenderedFrame>> _frameCache;
   uint64_t _frameCacheRevision = 0;
   int _frameCacheAnimation = -2;

   ReferenceSheet _reference;
   std::string _referenceTexturesOf;
   std::map<int, Texture> _referenceTextures;

   std::vector<Command> _commands;
   std::string _status;
   std::chrono::steady_clock::time_point _statusTime;
   bool _newCycleRequested = false;
   bool _openRequested = false;
   char _openPath[1024] = {};
   std::vector<std::string> _recentFiles;
   bool _layoutResetRequested = false;

   std::unique_ptr<MainToolbar> _toolbar;
   std::unique_ptr<AnimationsPanel> _animations;
   std::unique_ptr<ViewportPanel> _viewport;
   std::unique_ptr<TimelinePanel> _timeline;
   std::unique_ptr<PixelPanel> _pixel;
   std::unique_ptr<PropertiesPanel> _properties;
   std::unique_ptr<PoseLibraryPanel> _poseLibrary;
   std::unique_ptr<ExportDialog> _export;
   std::unique_ptr<CommandPalette> _palette;
};
