#include <imgui_internal.h>

#include "core/cycle_tools.h"
#include "editor/animations_panel.h"
#include "editor/appearance_controls.h"
#include "editor/command_palette.h"
#include "editor/editor.h"
#include "editor/example_gallery.h"
#include "editor/live_link_panel.h"
#include "editor/main_menu.h"
#include "editor/pixel_panel.h"
#include "editor/skins_panel.h"
#include "editor/sway_properties.h"
#include "editor/viewport_panel.h"

// The editor's commands, their shortcuts and the menu bar.

namespace
{
std::string openExampleCommand(const Example& example)
{
   return "Open example: " + exampleTitle(example);
}

// The Help menu's pages, opened in the web browser.
struct HelpPage
{
   const char* command;
   const char* url;
};

constexpr HelpPage helpPages[] = {
   {"Documentation", "https://github.com/varnholt/kinetik#start-here"},
   {"Your first animation", "https://github.com/varnholt/kinetik/blob/main/docs/first-animation.md"},
   {"Editing keys in the timeline", "https://github.com/varnholt/kinetik/blob/main/docs/dopesheet.md"},
   {"Report a problem", "https://github.com/varnholt/kinetik/issues/new"},
};

void openInBrowser(const char* url)
{
   const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
   if (platform.Platform_OpenInShellFn != nullptr)
   {
      platform.Platform_OpenInShellFn(ImGui::GetCurrentContext(), url);
   }
}
}  // namespace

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

void Editor::addCommand(
   std::string name,
   std::string shortcutLabel,
   ImGuiKeyChord chord,
   std::function<void()> run,
   std::function<bool()> isEnabled,
   CommandContext context,
   std::string goesBefore
)
{
   auto isEnabledHere = [this, context, isEnabled = std::move(isEnabled)] { return isContextActive(context) && isEnabled(); };
   _commands.push_back(
      {std::move(name), std::move(shortcutLabel), chord, std::move(run), std::move(isEnabledHere), context, std::move(goesBefore)}
   );
}

bool Editor::isContextActive(CommandContext context) const
{
   switch (context)
   {
      case CommandContext::Everywhere:
         return true;
      case CommandContext::RigMode:
         return _isRigMode;
      case CommandContext::Animating:
         return !_isRigMode;
   }
   return false;
}

void Editor::registerCommands()
{
   auto hasProjectCheck = [this] { return hasProject(); };
   auto hasAnimation = [this] { return animation() != nullptr; };
   auto always = [] { return true; };

   // First: the dopesheet's commands go before the pose commands on the same keys (see goesBefore).
   registerRigCommands();
   registerMeshCommands();
   registerAutoRigCommands();
   registerKeyCommands();
   registerImportCommands();
   registerSlotCommands();
   registerSoundCommands();
   registerMaskCommands();
   registerPathCommands();
   registerSwayCommands();
   registerActOutCommands();

   addCommand("Open project or Spine skeleton...", "Ctrl+O", ImGuiMod_Ctrl | ImGuiKey_O, [this] { choosePathToOpen(); }, always);
   for (const Example& example : examples())
   {
      addCommand(
         openExampleCommand(example), "", 0, [this, example] { closeProjectThen([this, example] { openExample(example); }); }, always
      );
   }
   addCommand("Save", "Ctrl+S", ImGuiMod_Ctrl | ImGuiKey_S, [this] { saveProject(); }, hasProjectCheck);
   addCommand(
      "Save as...", "Ctrl+Shift+S", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, [this] { chooseCharacterLocation(); }, hasProjectCheck
   );
   addCommand("Export...", "Ctrl+E", ImGuiMod_Ctrl | ImGuiKey_E, [this] { openExportDialog(); }, hasProjectCheck);
   addCommand("Export all animations now (last settings)", "", 0, [this] { exportAll(); }, hasProjectCheck);
   addCommand("Live link: send edits to running games", "", 0, [this] { _liveLinkPanel->setOn(*this, !_liveLinkPanel->isOn()); }, always);
   addCommand("Undo", "Ctrl+Z", ImGuiMod_Ctrl | ImGuiKey_Z, [this] { undo(); }, [this] { return _history.canUndo(); });
   addCommand("Redo", "Ctrl+Y / Ctrl+Shift+Z", ImGuiMod_Ctrl | ImGuiKey_Y, [this] { redo(); }, [this] { return _history.canRedo(); });
   _commands.back().secondChord = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z;
   addCommand("Play / pause", "Space", ImGuiKey_Space, [this] { togglePlay(); }, hasAnimation, CommandContext::Animating);
   addCommand("Previous frame", ",", ImGuiKey_Comma, [this] { stepFrame(-1); }, hasAnimation, CommandContext::Animating);
   addCommand("Next frame", ".", ImGuiKey_Period, [this] { stepFrame(1); }, hasAnimation, CommandContext::Animating);
   addCommand("First frame", "Home", ImGuiKey_Home, [this] { setFrame(0); }, hasAnimation, CommandContext::Animating);
   addCommand(
      "Last frame", "End", ImGuiKey_End, [this] { setFrame(animation()->frameCount - 1); }, hasAnimation, CommandContext::Animating
   );
   addCommand(
      "Flip the bend of the selected arm or leg",
      "Shift+B",
      ImGuiMod_Shift | ImGuiKey_B,
      [this] { flipSelectedBend(); },
      [this] { return canFlipSelectedBend(); }
   );
   addCommand("Key the full pose on this frame", "K", ImGuiKey_K, [this] { keyCurrentPose(); }, hasAnimation, CommandContext::Animating);
   addCommand("New skin", "", 0, [this] { _skinsPanel->addSkin(*this, false); }, hasProjectCheck);
   addCommand(
      "Show the next skin",
      "",
      0,
      [this] { showSkin((shownSkin() + 1 < static_cast<int>(rig().skins.size())) ? shownSkin() + 1 : defaultSkin); },
      [this] { return hasProject() && !rig().skins.empty(); }
   );
   addCommand(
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
   addCommand(
      "Delete keys on this frame",
      "Delete",
      ImGuiKey_Delete,
      [this] { edit("delete keys", [this] { removeKeysAt(*animation(), _frame); }); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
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
   addCommand(
      "Paste pose (keys it)",
      "Ctrl+V",
      ImGuiMod_Ctrl | ImGuiKey_V,
      [this] { edit("paste pose", [this] { keyPose(rig(), *animation(), _frame, *clipboardPose, KeyScope::Everything); }); },
      [this] { return (animation() != nullptr) && clipboardPose.has_value(); },
      CommandContext::Animating
   );
   addCommand(
      "Mirror pose (swap front and back limbs)",
      "M",
      ImGuiKey_M,
      [this]
      {
         const Pose mirrored = mirroredPose(rig(), pose());
         edit("mirror pose", [&] { keyPose(rig(), *animation(), _frame, mirrored, KeyScope::Everything); });
      },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Build second half from first half (mirrored)",
      "Ctrl+M",
      ImGuiMod_Ctrl | ImGuiKey_M,
      [this] { edit("mirror first half", [this] { mirrorFirstHalf(rig(), *animation()); }); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Close the loop (key frame 0 at the end)",
      "L",
      ImGuiKey_L,
      [this] { edit("close loop", [this] { closeLoop(rig(), *animation()); }); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Insert a frame here",
      "Insert",
      ImGuiKey_Insert,
      [this] { edit("insert frame", [this] { insertFrames(*animation(), _frame, 1); }); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Delete this frame",
      "Ctrl+Delete",
      ImGuiMod_Ctrl | ImGuiKey_Delete,
      [this] { edit("delete frame", [this] { deleteFrames(*animation(), _frame, 1); }); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand("Reverse animation", "", 0, [this] { edit("reverse", [this] { reverseAnimation(*animation()); }); }, hasAnimation);
   addCommand(
      "New cycle...", "Ctrl+Shift+N", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N, [this] { openNewCyclePopup(); }, hasProjectCheck
   );
   addCommand("Motion from video...", "", 0, [this] { openMotionFromVideo(); }, hasProjectCheck);
   addCommand("Live camera...", "", 0, [this] { openLiveCamera(); }, hasProjectCheck);
   addCommand("Copy animations from another character...", "", 0, [this] { openCopyAnimations(); }, hasProjectCheck);
   addCommand(
      "Rename animation",
      "F2",
      ImGuiKey_F2,
      [this] { _animationsPanel->startRename(_animationIndex); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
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
      hasAnimation,
      CommandContext::Animating
   );
   addCommand("Delete animation", "", 0, [this] { deleteAnimation(_animationIndex); }, hasAnimation);
   addCommand("Pose tool (rotate, drag hands and feet)", "Q", ImGuiKey_Q, [this] { tool = PoseTool::Pose; }, always);
   addCommand("Move tool (translate bones)", "W", ImGuiKey_W, [this] { tool = PoseTool::Move; }, always);
   addCommand("Chain tool (drag a tip, bend the bones above)", "E", ImGuiKey_E, [this] { tool = PoseTool::Chain; }, always);
   addCommand(
      "Push tool (drag the points of bending parts and paths on this frame)",
      "D",
      ImGuiKey_D,
      [this] { tool = PoseTool::Push; },
      [this] { return !_isRigMode; },
      CommandContext::Animating
   );
   addCommand("Toggle onion skin", "O", ImGuiKey_O, [this] { view.onion.enabled = !view.onion.enabled; }, always);
   addCommand("Toggle pixel grid", "G", ImGuiKey_G, [this] { view.showPixelGrid = !view.showPixelGrid; }, always);
   addCommand("Toggle bones", "B", ImGuiKey_B, [this] { view.showBones = !view.showBones; }, always);
   addCommand(
      "Toggle reference ghost (game frame behind the character)",
      "F",
      ImGuiKey_F,
      [this] { view.showReferenceGhost = !view.showReferenceGhost; },
      always
   );
   addCommand("Toggle motion path", "P", ImGuiKey_P, [this] { view.showMotionPath = !view.showMotionPath; }, always);
   addCommand("Fit the character into the stage", "Z", ImGuiKey_Z, [this] { _viewportPanel->requestFit(); }, hasProjectCheck);
   addCommand("Switch between keys and curves", "Ctrl+G", ImGuiMod_Ctrl | ImGuiKey_G, [this] { toggleGraph(); }, hasProjectCheck);
   addCommand("Reset panel layout", "", 0, [this] { _layoutResetRequested = true; }, always);
   addCommand("Show or hide the pixel preview", "", 0, [this] { _pixelPanel->setOpen(!_pixelPanel->isOpen()); }, hasProjectCheck);
   addCommand("Preferences...", "Ctrl+,", ImGuiMod_Ctrl | ImGuiKey_Comma, [this] { openPreferences(); }, always);
   appearance_controls::addCommands(*this);
   addCommand("Command palette", "Ctrl+K", ImGuiMod_Ctrl | ImGuiKey_K, [this] { openCommandPalette(); }, always);
   for (const HelpPage& page : helpPages)
   {
      addCommand(page.command, "", 0, [url = page.url] { openInBrowser(url); }, always);
   }
   for (const EasingPreset& preset : easingPresets())
   {
      const Curve curve = preset.curve;
      addCommand(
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
      const bool isPressed =
         ((c.chord != 0) && ImGui::IsKeyChordPressed(c.chord)) || ((c.secondChord != 0) && ImGui::IsKeyChordPressed(c.secondChord));
      if (isPressed && c.isEnabled())
      {
         c.run();
         return;
      }
   }
}

// The menu bar. Its menus appear in the order they are first named here.
void Editor::buildMainMenu()
{
   MainMenu& m = _mainMenu;
   m.addItem("File", "New character");
   m.addItem("File", "Open project or Spine skeleton...");
   m.addCustomItem(
      "File",
      [this]
      {
         if (!ImGui::BeginMenu("Open recent", !_userSettings.recentFiles.empty()))
         {
            return;
         }
         // A copy: opening a file reorders the list.
         for (const std::string& f : std::vector<std::string>(_userSettings.recentFiles))
         {
            if (ImGui::MenuItem(f.c_str()))
            {
               closeProjectThen([this, f] { openProject(f); });
            }
         }
         ImGui::EndMenu();
      }
   );
   m.addCustomItem(
      "File",
      [this]
      {
         if (!ImGui::BeginMenu("Open example", !examples().empty()))
         {
            return;
         }
         for (const Example& example : examples())
         {
            if (ImGui::MenuItem(exampleTitle(example).c_str()))
            {
               closeProjectThen([this, example] { openExample(example); });
            }
         }
         ImGui::EndMenu();
      }
   );
   m.addItem("File", "Save");
   m.addItem("File", "Save as...");
   m.addSeparator("File");
   for (const Importer& importer : _importers.all())
   {
      if (!importer.fileMenuCommand.empty())
      {
         m.addItem("File", importer.fileMenuCommand);
      }
   }
   m.addItem("File", "Update parts from the layered file");
   m.addItem("File", "Live link: send edits to running games");
   m.addSeparator("File");
   m.addItem("File", "Export...");

   // Undo names what it undoes.
   m.addCustomItem(
      "Edit",
      [this]
      {
         const std::string undoLabel = _history.canUndo() ? "Undo " + _history.nextUndoLabel() : std::string("Undo");
         if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, _history.canUndo()))
         {
            undo();
         }
      }
   );
   m.addItem("Edit", "Redo");
   m.addSeparator("Edit");
   m.addItem("Edit", "Copy pose");
   m.addItem("Edit", "Paste pose (keys it)");
   m.addSeparator("Edit");
   m.addItem("Edit", "Select the keys on this frame");
   m.addItem("Edit", "Copy keys");
   m.addItem("Edit", "Paste keys");
   m.addSeparator("Edit");
   m.addItem("Edit", "Key the full pose on this frame");
   m.addItem("Edit", "Delete keys on this frame");
   m.addItem("Edit", "Toggle auto key");
   m.addSeparator("Edit");
   m.addItem("Edit", "Preferences...");

   for (const char* command :
        {"New cycle...",
         "Motion from video...",
         "Live camera...",
         "Copy animations from another character...",
         "Rename animation",
         "Duplicate animation",
         "Reverse animation",
         "Delete animation"})
   {
      m.addItem("Animation", command);
   }
   m.addSeparator("Animation");
   for (const char* command :
        {"Mirror pose (swap front and back limbs)",
         "Build second half from first half (mirrored)",
         "Close the loop (key frame 0 at the end)",
         "Insert a frame here",
         "Delete this frame"})
   {
      m.addItem("Animation", command);
   }
   m.addSeparator("Animation");
   for (const char* command : {swayCommand::add, swayCommand::bake, swayCommand::remove})
   {
      m.addItem("Animation", command);
   }

   // The view switches show a check mark, so they are drawn as toggles rather than commands.
   m.addCustomItem(
      "View",
      [this]
      {
         ImGui::MenuItem("Bones", "B", &view.showBones);
         ImGui::MenuItem("Onion skin", "O", &view.onion.enabled);
         // The ghost and the grid belong to pixel art, which the pixel preview stands for.
         if (_pixelPanel->isOpen())
         {
            ImGui::MenuItem("Reference ghost", "F", &view.showReferenceGhost);
            ImGui::MenuItem("Pixel grid", "G", &view.showPixelGrid);
         }
         ImGui::MenuItem("Motion path", "P", &view.showMotionPath);
         ImGui::MenuItem("Sprite cell", nullptr, &view.showCell);
      }
   );
   m.addSeparator("View");
   m.addCustomItem(
      "View",
      [this]
      {
         bool isOpen = _pixelPanel->isOpen();
         if (ImGui::MenuItem("Pixel preview", nullptr, &isOpen, hasProject()))
         {
            _pixelPanel->setOpen(isOpen);
         }
      }
   );
   m.addItem("View", "Fit the character into the stage");
   m.addItem("View", "Switch between keys and curves");
   m.addItem("View", "Reset panel layout");
   m.addSeparator("View");
   m.addCustomItem(
      "View",
      [this]
      {
         if (ImGui::BeginMenu("Appearance"))
         {
            appearance_controls::drawMenu(*this);
            ImGui::EndMenu();
         }
      }
   );

   m.addItem("Help", "Command palette");
   m.addSeparator("Help");
   for (const HelpPage& page : helpPages)
   {
      m.addItem("Help", page.command);
   }
   m.addSeparator("Help");
   m.addCustomItem("Help", [] { ImGui::MenuItem("Kinetik " KINETIK_VERSION, nullptr, false, false); });
}
