#include <imgui_internal.h>

#include "core/cycle_tools.h"
#include "editor/animations_panel.h"
#include "editor/command_palette.h"
#include "editor/editor.h"
#include "editor/main_menu.h"
#include "editor/skins_panel.h"
#include "editor/viewport_panel.h"

// The editor's commands, their shortcuts and the menu bar.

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
         if (!ImGui::BeginMenu("Open recent", !_recentFiles.empty()))
         {
            return;
         }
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
   );
   m.addItem("File", "Save");
   m.addSeparator("File");
   for (const Importer& importer : _importers.all())
   {
      if (!importer.fileMenuCommand.empty())
      {
         m.addItem("File", importer.fileMenuCommand);
      }
   }
   m.addItem("File", "Update parts from the layered file");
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
   m.addItem("Edit", "Key the full pose on this frame");
   m.addItem("Edit", "Delete keys on this frame");
   m.addItem("Edit", "Toggle auto key");

   for (const char* command :
        {"New cycle...", "Motion from video...", "Rename animation", "Duplicate animation", "Reverse animation", "Delete animation"})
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

   // The view switches show a check mark, so they are drawn as toggles rather than commands.
   m.addCustomItem(
      "View",
      [this]
      {
         ImGui::MenuItem("Bones", "B", &view.showBones);
         ImGui::MenuItem("Onion skin", "O", &view.onion.enabled);
         ImGui::MenuItem("Reference ghost", "F", &view.showReferenceGhost);
         ImGui::MenuItem("Pixel grid", "G", &view.showPixelGrid);
         ImGui::MenuItem("Motion path", "P", &view.showMotionPath);
         ImGui::MenuItem("Sprite cell", nullptr, &view.showCell);
      }
   );
   m.addSeparator("View");
   m.addItem("View", "Fit the puppet into the stage");
   m.addItem("View", "Switch between keys and curves");
   m.addItem("View", "Reset panel layout");

   m.addItem("Help", "Command palette");
   m.addSeparator("Help");
   m.addCustomItem("Help", [] { ImGui::MenuItem("Kinetik " KINETIK_VERSION, nullptr, false, false); });
}
