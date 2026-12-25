// The editor's commands and importers, checked without opening a window.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <chrono>
#include <cmath>
#include <numbers>
#include <optional>
#include <thread>

#include <live_link_client.h>

#include "check.h"
#include "core/key_edits.h"
#include "core/rig_building.h"
#include "editor/act_out_panel.h"
#include "editor/auto_rig_dialog.h"
#include "editor/editor.h"
#include "editor/live_camera_panel.h"
#include "editor/live_link_panel.h"
#include "editor/pixel_panel.h"
#include "editor/scripted_mouse.h"
#include "editor/viewport_panel.h"
#include "exporters/exporter_registry.h"
#include "layered_fixtures.h"

namespace
{
Command commandOn(const std::string& name, ImGuiKeyChord chord, CommandContext context, const std::string& goesBefore = {})
{
   Command command;
   command.name = name;
   command.chord = chord;
   command.context = context;
   command.goesBefore = goesBefore;
   return command;
}

void testShortcutClashRules(const Check& check)
{
   const auto clashes = [](std::vector<Command> commands) { return findShortcutClashes(commands).size(); };
   check(
      clashes({commandOn("a", ImGuiKey_H, CommandContext::Everywhere), commandOn("b", ImGuiKey_H, CommandContext::RigMode)}) == 1,
      "a shortcut used everywhere and in Rig mode clashes"
   );
   check(
      clashes({commandOn("a", ImGuiKey_H, CommandContext::Animating), commandOn("b", ImGuiKey_H, CommandContext::RigMode)}) == 0,
      "Rig mode and animating may share a shortcut"
   );
   check(
      clashes({commandOn("a", ImGuiKey_C, CommandContext::Animating, "b"), commandOn("b", ImGuiKey_C, CommandContext::Everywhere)}) == 0,
      "a command may deliberately go before another on the same shortcut"
   );
   check(
      clashes({commandOn("b", ImGuiKey_C, CommandContext::Everywhere), commandOn("a", ImGuiKey_C, CommandContext::Animating, "b")}) == 1,
      "going before another command only works when added first"
   );
   Command redo = commandOn("redo", ImGuiMod_Ctrl | ImGuiKey_Y, CommandContext::Everywhere);
   redo.secondChord = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z;
   check(
      clashes({redo, commandOn("b", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, CommandContext::Everywhere)}) == 1,
      "a command's second shortcut clashes too"
   );
}

// Scripted mouse input for pictures and recordings: a drag glides between its points, a click
// lands exactly on its point and presses and releases once.
void testScriptedMouse(const Check& check)
{
   ScriptedMouse mouse;
   mouse.add({.x = 100, .y = 50, .button = 0, .isReleasing = false});
   mouse.add({.x = 160, .y = 80});
   mouse.add({.x = 160, .y = 80, .button = 0, .isPressing = false});
   const int step = ScriptedMouse::framesPerStep;
   check(mouse.frameCount() == 3 * step, "three steps take their frames");

   const MouseFrame press = mouse.frame(1);
   check((press.x == 100) && (press.y == 50) && (press.pressedButton == 0), "the drag presses at its first point");
   check(press.releasedButton < 0, "a press step keeps the button down");

   const MouseFrame halfway = mouse.frame(step + (step / 2) - 1);
   check((halfway.x == 130) && (halfway.y == 65), "the move glides halfway in half its frames");
   check((mouse.frame(2 * step - 1).x == 160), "the move arrives at its point");

   bool isReleased = false;
   for (int frame = 0; frame < mouse.frameCount() + step; ++frame)
   {
      const MouseFrame now = mouse.frame(frame);
      check((now.pressedButton < 0) || (frame == 1), "the button goes down once");
      isReleased = isReleased || (now.releasedButton == 0);
   }
   check(isReleased, "the drag releases at its last point");
   check(mouse.frame(10 * step).x == 160, "after the last step the mouse rests there");
}

void testEditorShortcuts(const Check& check, const Editor& editor)
{
   const auto clashes = findShortcutClashes(editor.commands());
   for (const auto& [first, second] : clashes)
   {
      std::printf("  %s and %s share %s\n", first->name.c_str(), second->name.c_str(), first->shortcutLabel.c_str());
   }
   check(clashes.empty(), "no two editor commands share a shortcut where both could run");
}

void testImporters(const Check& check, Editor& editor)
{
   const ImporterRegistry& importers = editor.importers();
   const Importer* layers = importers.forFile("hero.PSD", false);
   check((layers != nullptr) && layers->reads("hero.aseprite"), "Photoshop and Aseprite files find the layer importer");
   check(importers.forFile("walk.mp4", false) == nullptr, "a video needs an open project");
   check(importers.forFile("walk.mp4", true) != nullptr, "a video opens Motion from video in a project");
   check(importers.forFile("arm.png", true) == nullptr, "images come in together when dropped, not one by one");

   const auto folder = testTempRoot() / "importers";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   for (const char* name : {"parts/b.png", "parts/a.PNG", "parts/notes.txt", "head.png"})
   {
      std::ofstream(folder / name) << "x";
   }
   const auto files = filesOfKinds({folder / "parts", folder / "head.png", folder / "readme.md"}, partImageKinds());
   check(
      (files.size() == 3) && (files[0].filename() == "a.PNG") && (files[1].filename() == "b.png") && (files[2].filename() == "head.png"),
      "a folder stands for its images in name order"
   );
}

void testStageMenusNameCommands(const Check& check, const Editor& editor)
{
   for (const bool isRigMode : {false, true})
   {
      for (const char* command : ViewportPanel::stageMenuCommands(isRigMode))
      {
         if (command != nullptr)
         {
            check(editor.findCommand(command) != nullptr, std::string("the stage menu's ") + command + " is a command");
         }
      }
   }
}

void testCopyAnimationsCommand(const Check& check, const Editor& editor)
{
   const Command* command = editor.findCommand("Copy animations from another character...");
   check(command != nullptr, "copying animations from another character is a command");
   check((command != nullptr) && !command->isEnabled(), "copying animations needs an open project");
}

// The editor headless with the live link on, and a C++ game: an edit reaches the game.
void testLiveLinkSendsEdits(const Check& check, Editor& editor)
{
   constexpr std::chrono::seconds timeout{10};
   constexpr std::chrono::milliseconds pause{5};
   LiveLinkPanel& link = editor.liveLinkPanel();
   check(!link.isOn(), "the live link is off until the artist turns it on");
   editor.openProject(EXAMPLE_PROJECT_FILE);
   LiveLinkPanel::setSettings(editor, {0, false});
   link.setOn(editor, true);
   check(link.isOn(), "the live link starts");

   live_link::Client game("test game");
   std::optional<live_link::Snapshot> received;
   std::optional<live_link::Playback> playback;
   game.onSnapshot = [&](const live_link::Snapshot& snapshot) { received = snapshot; };
   game.onPlayback = [&](const live_link::Playback& shown) { playback = shown; };
   check(game.connect("127.0.0.1", link.server().port()), "a game connects to the editor");
   const auto pumpUntil = [&](const auto& isDone)
   {
      const auto end = std::chrono::steady_clock::now() + timeout;
      while (!isDone() && (std::chrono::steady_clock::now() < end))
      {
         link.update(editor);
         game.poll();
         std::this_thread::sleep_for(pause);
      }
      return isDone();
   };
   check(pumpUntil([&] { return received.has_value() && playback.has_value(); }), "the game gets the character and the animation shown");
   if (!received)
   {
      return;
   }
   const std::string before = received->skeleton;
   const uint64_t revisionBefore = received->revision;
   editor.edit("Move the root", [&] { editor.project().spine.rig.bones[0].position.x += 17; });
   check(
      pumpUntil([&] { return received->revision > revisionBefore; }) && (received->skeleton != before),
      "after an edit the game gets the changed character"
   );

   const std::string shownBefore = playback->animation;
   const int other = (editor.animationIndex() == 0) ? 1 : 0;
   editor.selectAnimation(other);
   const std::string otherName = editor.project().spine.animations[other].name;
   check(pumpUntil([&] { return playback->animation == otherName; }), "the game follows the animation picked in the editor");

   game.requestPlay(shownBefore);
   check(
      pumpUntil([&] { return editor.isPlaying() && (editor.animation()->name == shownBefore); }),
      "a game can start an animation in the editor"
   );
   link.setOn(editor, false);
}
// One pass of acting out: `bone` turns by a swing on every frame, fed without a mouse.
void actOutPass(Editor& editor, int bone, double degrees)
{
   ActOutPanel& actOut = editor.actOutPanel();
   const int frameCount = editor.animation()->frameCount;
   for (int frame = 0; frame < frameCount; ++frame)
   {
      editor.setFrame(frame);
      Pose pose = editor.pose();
      pose.bones[static_cast<size_t>(bone)].rotation += degrees * std::sin(2.0 * std::numbers::pi * frame / frameCount);
      actOut.capture(editor, pose, {bone});
   }
   actOut.finishPass(editor);
}

// Acting out: each pass is one undo step, passes layer limbs, the detail cleans up the last one.
void testActOutRecording(const Check& check, Editor& editor)
{
   editor.selectAnimation(0);
   const Animation original = *editor.animation();
   // the first bones under the root of the example: two limbs to layer
   const int first = 1;
   const int second = 2;
   const auto rotateKeys = [&](int bone) -> size_t
   {
      const auto it = editor.animation()->bones.find(bone);
      return (it == editor.animation()->bones.end()) ? 0 : it->second.rotate.size();
   };
   const size_t secondKeysBefore = rotateKeys(second);

   ActOutPanel& actOut = editor.actOutPanel();
   check(editor.findCommand(actOutCommand::record) != nullptr, "acting out has a command with a shortcut");
   actOut.start(editor, false);
   check(actOut.isRecording() && editor.isPlaying(), "recording plays the animation");
   constexpr double swing = 35.0;
   actOutPass(editor, first, swing);
   check(editor.nextUndoLabel().starts_with("act out"), "a recording pass is one undo step");
   const size_t firstKeys = rotateKeys(first);
   check(firstKeys > 0, "the dragged bone gets keys");
   actOutPass(editor, second, -swing);
   check(rotateKeys(first) == firstKeys, "the next loop keeps what the first one recorded");
   check(rotateKeys(second) != secondKeysBefore, "and layers the next limb on top");
   actOut.stop(editor);
   check(!actOut.isActive() && !editor.isPlaying(), "stopping ends the recording and the playback");

   check(actOut.canCleanUpLastPass(editor), "right after recording the last pass can be cleaned up");
   actOut.cleanUpLastPass(editor, {.detail = 1.0, .smoothing = 0});
   const int manyKeys = actOut.lastKeyCount();
   actOut.cleanUpLastPass(editor, {.detail = 0.0, .smoothing = 0});
   check(actOut.lastKeyCount() < manyKeys, "the detail slider changes how many keys the pass keeps");
   check(editor.nextUndoLabel().starts_with("act out"), "cleaning up adds no undo step");

   editor.undo();
   check((rotateKeys(second) == secondKeysBefore) && (rotateKeys(first) == firstKeys), "undo takes back one pass");
   editor.undo();
   const size_t firstKeysOriginally = original.bones.contains(first) ? original.bones.at(first).rotate.size() : 0;
   check(rotateKeys(first) == firstKeysOriginally, "and the next undo the one before");
   check(!actOut.canCleanUpLastPass(editor), "after undo there is nothing to clean up");
}

// A person facing the camera, whole body in the picture, waving both arms: `wave` from hanging
// (0) to raised sideways (1).
BodyFrame wavingPerson(double wave)
{
   BodyFrame body;
   const auto set = [&](Joint joint, Vec2 position) { body[joint] = {position, 0.9}; };
   const double raise = wave * std::numbers::pi * 0.5;
   set(Joint::HeadTop, {320, 60});
   set(Joint::Nose, {320, 100});
   set(Joint::LeftEar, {335, 95});
   set(Joint::RightEar, {305, 95});
   set(Joint::Neck, {320, 130});
   set(Joint::HipCentre, {320, 270});
   for (const double side : {-1.0, 1.0})
   {
      const bool isLeft = side > 0;  // facing the camera, the left side is on the picture's right
      const Vec2 shoulder{320 + side * 35, 135};
      const Vec2 arm{side * std::sin(raise), std::cos(raise)};
      set(isLeft ? Joint::LeftShoulder : Joint::RightShoulder, shoulder);
      set(isLeft ? Joint::LeftElbow : Joint::RightElbow, shoulder + arm * 60.0);
      set(isLeft ? Joint::LeftWrist : Joint::RightWrist, shoulder + arm * 115.0);
      set(isLeft ? Joint::LeftHip : Joint::RightHip, {320 + side * 20, 270});
      set(isLeft ? Joint::LeftKnee : Joint::RightKnee, {320 + side * 22, 345});
      set(isLeft ? Joint::LeftAnkle : Joint::RightAnkle, {320 + side * 24, 420});
      set(isLeft ? Joint::LeftHeel : Joint::RightHeel, {320 + side * 24, 428});
      set(isLeft ? Joint::LeftBigToe : Joint::RightBigToe, {320 + side * 30, 432});
   }
   return body;
}

// True if both animations put every bone in the same place on every frame.
bool movesAlike(const Rig& rig, const Animation& a, const Animation& b)
{
   for (int frame = 0; frame <= std::max(a.frameCount, b.frameCount); ++frame)
   {
      const WorldPose first = solveWorld(rig, samplePose(rig, a, frame));
      const WorldPose second = solveWorld(rig, samplePose(rig, b, frame));
      for (size_t bone = 0; bone < rig.bones.size(); ++bone)
      {
         const int index = static_cast<int>(bone);
         if (lengthOf(first.origin(index) - second.origin(index)) > 1e-6)
         {
            return false;
         }
      }
   }
   return true;
}

// The live camera: the character copies the person on the stage without keying it; recording
// with the camera is one undo step per loop, like acting out with the mouse.
void testLiveCameraRecording(const Check& check, Editor& editor)
{
   editor.selectAnimation(0);
   const Animation original = *editor.animation();
   LiveCameraPanel& live = editor.liveCameraPanel();
   constexpr double secondsPerPicture = 1.0 / 30;
   double seconds = 0;
   const auto showPerson = [&](double wave)
   {
      live.follow(editor, {Image(), wavingPerson(wave), seconds});
      seconds += secondsPerPicture;
   };
   for (int picture = 0; picture < 30; ++picture)
   {
      showPerson(0.5 + 0.5 * std::sin(picture * 0.3));
   }
   check(live.isFollowing(), "the live camera follows a person in the picture");
   check(
      editor.hasUnkeyedChanges() && movesAlike(editor.rig(), *editor.animation(), original),
      "the character copies the person without keying anything"
   );

   live.setFollowedParts({.head = false, .body = false, .arms = true, .legs = false});
   showPerson(1.0);
   const Pose raised = editor.pose();
   showPerson(0.0);
   const Pose hanging = editor.pose();
   const int hand = editor.rig().findBone("ik_hand_front");
   const int thigh = editor.rig().findBone("thigh_front");
   check(
      lengthOf(raised.bones[static_cast<size_t>(hand)].position - hanging.bones[static_cast<size_t>(hand)].position) > 1.0,
      "raised arms raise the character's hands"
   );
   check(
      raised.bones[static_cast<size_t>(thigh)].rotation == hanging.bones[static_cast<size_t>(thigh)].rotation,
      "with only the arms following, the legs keep their keys"
   );

   ActOutPanel& actOut = editor.actOutPanel();
   actOut.start(editor, false, ActOutPanel::Performer::Camera);
   check(actOut.isRecordingFromCamera(), "recording can take the person in front of the camera");
   for (int frame = 0; frame < editor.animation()->frameCount; ++frame)
   {
      editor.setFrame(frame);
      showPerson(0.5 + 0.5 * std::sin(frame * 0.5));
   }
   actOut.finishPass(editor);
   check(editor.nextUndoLabel() == "act out with the camera", "a loop recorded with the camera is one undo step");
   check(!movesAlike(editor.rig(), *editor.animation(), original), "and keys the moves");
   actOut.stop(editor);
   editor.undo();
   check(movesAlike(editor.rig(), *editor.animation(), original), "undo takes the whole loop back");
   live.setFollowedParts({});
}
}  // namespace

// A picture auto-rigged whole starts a project in Rig mode; Rig mode's Auto-rig then cuts it into
// parts on the suggested bones, as one step that undo takes back.
void testAutoRigCommands(const Check& check)
{
   const auto folder = testTempRoot() / "auto_rig_editor";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   Image picture(40, 120);
   picture.clear({0, 0, 0, 0});
   for (int y = 10; y < 110; ++y)
   {
      for (int x = 12; x < 28; ++x)
      {
         picture.at(x, y) = {200, 120, 60, 255};
      }
   }
   savePng(picture, folder / "worm.png");

   Editor editor(emptyTestFolder("auto_rig_settings"));
   AutoRigPlan whole;
   whole.source = folder / "worm.png";
   whole.proposal = withWholePicture(proposeFromShape(picture), "worm", picture);
   whole.drawing = {picture.width, picture.height, false, {{"worm", picture, 0, 0}}};
   editor.applyAutoRig(whole);
   check(editor.hasProject() && editor.isRigMode(), "auto-rigging a picture starts a character in Rig mode");
   check(!editor.pixelPanel().isOpen(), "an auto-rigged picture opens without the pixel preview");
   if (!editor.hasProject())
   {
      return;
   }
   check((editor.rig().slots.size() == 1) && (editor.rig().findBone("body_1") >= 0), "the whole picture hangs on the suggested bones");

   AutoRigPlan cut;
   cut.proposal = proposeFromShape(picture);
   cut.drawing = cutIntoParts(picture, cut.proposal);
   cut.replacedPart = 0;
   editor.applyAutoRig(cut);
   const Rig& rig = editor.rig();
   check(rig.slots.size() == 3, "the one picture is cut into a part per bone");
   bool partsOnBones = true;
   for (const SlotData& slot : rig.slots)
   {
      partsOnBones = partsOnBones && (rig.bones[slot.bone].name == slot.name);
   }
   check(partsOnBones, "each cut part hangs on its bone");
   editor.undo();
   check(editor.rig().slots.size() == 1, "undo brings the whole picture back");

   AutoRigPlan bending = whole;
   bending.source.clear();
   bending.replacedPart = 0;
   bending.bends = true;
   editor.applyAutoRig(bending);
   const Rig& bent = editor.rig();
   check(
      (bent.slots.size() == 1) && bent.slots[0].attachments.front().mesh.has_value(),
      "the picture can be one mesh that bends with the bones"
   );
}

namespace
{
// Waits for the editor's export to finish, as its frames would.
bool waitForExport(Editor& editor)
{
   const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(120);
   while (editor.isExporting() && (std::chrono::steady_clock::now() < end))
   {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
   }
   editor.updateExport();
   return !editor.isExporting();
}

// Exporting runs beside the editor: it returns at once, then reports; it can be cancelled.
void testExportRunsInTheBackground(const Check& check)
{
   Editor editor(emptyTestFolder("export_editor"));
   editor.openProject(EXAMPLE_PROJECT_FILE);
   const auto folder = emptyTestFolder("export_editor_files");
   editor.project().settings.exports.folder = folder.string();

   editor.exportAll();
   check(editor.isExporting() && (editor.statusMessage() == "Exporting..."), "export returns at once and runs beside the editor");
   check(waitForExport(editor), "the export finishes");
   check(editor.statusMessage().starts_with("Exported "), "the status bar reports the finished export: " + editor.statusMessage());
   check(!std::filesystem::is_empty(folder), "the files are written");

   std::filesystem::remove_all(folder);
   editor.exportAll();
   editor.cancelExport();
   check(waitForExport(editor), "a cancelled export stops");
   check(editor.statusMessage().starts_with("Export cancelled"), "the status bar says the export was cancelled");
}

// Opening another project asks first when the open one has unsaved changes: Cancel keeps it,
// Discard opens the other, Save saves first.
void testAskBeforeLosingChanges(const Check& check)
{
   const auto folder = emptyTestFolder("unsaved_changes");
   const std::filesystem::path example = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(example, folder, std::filesystem::copy_options::recursive);
   const auto projectFile = folder / "spine" / std::filesystem::path(EXAMPLE_PROJECT_FILE).filename();
   Editor editor(folder);
   editor.openProject(projectFile);
   bool isClosed = false;
   editor.closeProjectThen([&] { isClosed = true; });
   check(isClosed && !editor.isAskingAboutUnsavedChanges(), "with nothing unsaved the project closes without a question");

   editor.edit("rename", [&] { renamePart(editor.project().spine.rig, 0, "renamed_part"); });
   editor.openFile(EXAMPLE_PROJECT_FILE);
   check(editor.isAskingAboutUnsavedChanges(), "opening another project asks about the unsaved changes");
   editor.answerUnsavedChanges(UnsavedChangesAnswer::Cancel);
   check(
      !editor.isAskingAboutUnsavedChanges() && (editor.project().projectFile() == projectFile) && editor.hasUnsavedChanges(),
      "Cancel keeps the project open with its changes"
   );

   isClosed = false;
   editor.closeProjectThen([&] { isClosed = true; });
   editor.answerUnsavedChanges(UnsavedChangesAnswer::Save);
   check(isClosed && !editor.hasUnsavedChanges(), "Save saves, then goes on");
   Editor reopened(folder);
   reopened.openProject(projectFile);
   check(reopened.hasProject() && (reopened.rig().findSlot("renamed_part") >= 0), "the saved project holds the change");

   editor.edit("rename again", [&] { renamePart(editor.project().spine.rig, 0, "other_name"); });
   editor.openFile(EXAMPLE_PROJECT_FILE);
   editor.answerUnsavedChanges(UnsavedChangesAnswer::Discard);
   check(editor.project().projectFile() == std::filesystem::path(EXAMPLE_PROJECT_FILE), "Discard opens the other project");
}

// Changes to the project settings mark the project unsaved and can be undone; Save writes them.
void testSettingsChangesAreUndoable(const Check& check)
{
   const auto folder = emptyTestFolder("settings_undo");
   const std::filesystem::path example = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(example, folder, std::filesystem::copy_options::recursive);
   const auto projectFile = folder / "spine" / std::filesystem::path(EXAMPLE_PROJECT_FILE).filename();
   Editor editor(folder);
   editor.openProject(projectFile);
   ProjectSettings& settings = editor.project().settings;
   const std::string folderBefore = settings.exports.folder;
   editor.editSettings("export folder", [&] { settings.exports.folder = "elsewhere"; });
   check(editor.hasUnsavedChanges(), "changing the export settings marks the project unsaved");
   editor.editSettings("reference sheet", [&] { settings.reference.sheet = "game.png"; });
   editor.undo();
   check(settings.reference.sheet.empty() || (settings.reference.sheet != "game.png"), "undo takes the reference sheet back");
   check(settings.exports.folder == "elsewhere", "and keeps the earlier change");
   editor.undo();
   check(settings.exports.folder == folderBefore, "undo takes the export folder back");
   editor.redo();
   check(settings.exports.folder == "elsewhere", "redo makes the change again");
   editor.saveProject();
   Editor reopened(folder);
   reopened.openProject(projectFile);
   check(reopened.hasProject() && (reopened.project().settings.exports.folder == "elsewhere"), "Save writes the changed settings");

   editor.edit("rename", [&] { renamePart(editor.project().spine.rig, 0, "renamed_part"); });
   editor.saveCharacterAs(folder / "copy" / "hero.json");
   editor.undo();
   check(editor.project().settings.exports.sheetName == "hero", "undo after Save As keeps the new sheet name");
}

// The Export dialog can write just the animations the artist ticks.
void testExportOnlyChosenAnimations(const Check& check)
{
   Editor editor(emptyTestFolder("export_chosen"));
   editor.openProject(EXAMPLE_PROJECT_FILE);
   const auto folder = emptyTestFolder("export_chosen_files");
   ExportSettings& settings = editor.project().settings.exports;
   settings.folder = folder.string();
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(settings, exporter->id() == "gif");
   }
   editor.exportOnly({"walk", "wave"});
   check(waitForExport(editor), "the export of chosen animations finishes");
   std::vector<std::string> names;
   for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
   {
      names.push_back(entry.path().filename().string());
   }
   const auto hasFileFor = [&](const std::string& animation)
   { return std::ranges::any_of(names, [&](const std::string& name) { return name.contains(animation); }); };
   check(hasFileFor("walk") && hasFileFor("wave"), "the chosen animations are written");
   check(!hasFileFor("dance") && !hasFileFor("run"), "the other animations are not written");
}

// The skin on screen is saved with the project and shown again when it opens.
void testShownSkinIsRemembered(const Check& check)
{
   const auto folder = emptyTestFolder("shown_skin");
   const std::filesystem::path example = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(example, folder, std::filesystem::copy_options::recursive);
   const auto projectFile = folder / "spine" / std::filesystem::path(EXAMPLE_PROJECT_FILE).filename();
   {
      Editor editor(folder);
      editor.openProject(projectFile);
      editor.project().spine.rig.skins.push_back({"armour", {}});
      editor.showSkin(0);
      editor.saveProject();
   }
   Editor reopened(folder);
   reopened.openProject(projectFile);
   check(reopened.hasProject() && (reopened.shownSkin() == 0), "the skin shown when saving is shown again after opening");
}

// Renaming a part keeps its colour keys through saving and opening.
void testRenamedPartKeepsColorKeys(const Check& check)
{
   const auto folder = emptyTestFolder("renamed_part");
   const std::filesystem::path example = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(example, folder, std::filesystem::copy_options::recursive);
   const auto projectFile = folder / "spine" / std::filesystem::path(EXAMPLE_PROJECT_FILE).filename();
   {
      Editor editor(folder);
      editor.openProject(projectFile);
      setKey(editor.project().spine.animations[0].colors[0], 1, Color{1, 0, 0, 0.5});
      editor.editRig("rename", [&] { renamePart(editor.project().spine.rig, 0, "renamed_part"); });
      editor.saveProject();
   }
   Editor reopened(folder);
   reopened.openProject(projectFile);
   const Animation& animation = reopened.project().spine.animations[0];
   const int slot = reopened.rig().findSlot("renamed_part");
   check((slot >= 0) && animation.colors.contains(slot) && !animation.colors.at(slot).empty(), "a renamed part keeps its colour keys");
}

// Picking a part's tint black while animating keys it on the frame, with the light colour, as
// Spine keys both; turning tint black off drops its keys.
void testTintBlackIsKeyed(const Check& check)
{
   Editor editor(emptyTestFolder("tint_black"));
   editor.openProject(EXAMPLE_PROJECT_FILE);
   editor.selectAnimation(0);
   editor.setFrame(3);
   editor.setSlotTintBlack(0, true);
   editor.beginEdit("change tint black");
   editor.applySlotDarkColor(0, Color{1, 0, 0, 1});
   Animation& animation = editor.project().spine.animations[0];
   check(animation.darkColors.contains(0) && (findKey(animation.darkColors[0], 3) != nullptr), "a picked tint black is keyed on the frame");
   check(animation.colors.contains(0) && (findKey(animation.colors[0], 3) != nullptr), "the light colour is keyed with it");
   check(editor.pose().darkColors[0] == Color{1, 0, 0, 1}, "the frame shows the keyed tint black");
   editor.undo();
   check(!editor.project().spine.animations[0].darkColors.contains(0), "undo takes the tint black key back");
   editor.applySlotDarkColor(0, Color{0, 1, 0, 1});
   editor.setSlotTintBlack(0, false);
   check(
      !editor.project().spine.animations[0].darkColors.contains(0) && !editor.rig().slots[0].dark, "turning tint black off drops its keys"
   );
}

// Save as writes the character with its images to a new place, and goes on there.
void testSaveAs(const Check& check)
{
   const auto folder = emptyTestFolder("save_as");
   Editor editor(folder);
   editor.openProject(EXAMPLE_PROJECT_FILE);
   const size_t animations = editor.project().spine.animations.size();
   editor.saveCharacterAs(folder / "copy" / "hero.json");
   check(editor.project().projectFile() == folder / "copy" / "hero.kinetik.json", "the editor goes on with the saved copy");

   Editor reopened(folder);
   reopened.openProject(folder / "copy" / "hero.kinetik.json");
   check(reopened.hasProject() && (reopened.project().spine.animations.size() == animations), "the copy opens with every animation");
   const auto pngCount = [](const std::filesystem::path& imageFolder)
   {
      std::error_code error;
      return std::ranges::count_if(
         std::filesystem::directory_iterator(imageFolder, error), [](const auto& entry) { return entry.path().extension() == ".png"; }
      );
   };
   check(
      (pngCount(reopened.project().spine.imagesFolder) > 0) &&
         (pngCount(reopened.project().spine.imagesFolder) == pngCount(Project::open(EXAMPLE_PROJECT_FILE)->spine.imagesFolder)),
      "the copy has the part images"
   );
}

// An example opens as it ships; saving puts a copy in a new folder and leaves the example as it is.
void testExampleStaysUnchanged(const Check& check)
{
   const auto folder = emptyTestFolder("example_copy");
   const std::filesystem::path player = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::create_directories(folder / "shipped");
   std::filesystem::copy(player, folder / "shipped" / "player", std::filesystem::copy_options::recursive);
   const std::vector<Example> examples = findExamples({folder / "shipped"});
   if (examples.empty())
   {
      check(false, "the test example is found");
      return;
   }
   const auto readSkeleton = [](const std::filesystem::path& file)
   {
      std::ifstream in(file, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(in), {});
   };
   const std::filesystem::path shippedSkeleton = examples[0].projectFile.parent_path() / "player.json";
   const std::string before = readSkeleton(shippedSkeleton);

   Editor editor(folder);
   editor.openExample(examples[0]);
   check(editor.hasProject() && editor.needsSaveLocation(), "an example opens and asks where to save");
   editor.editRig("rename", [&] { renamePart(editor.project().spine.rig, 0, "renamed_part"); });
   editor.saveCharacterAs(folder / "mine");
   const std::filesystem::path copy = folder / "mine" / "spine" / "player.kinetik.json";
   check(editor.project().projectFile() == copy, "saving goes on with a copy in the new folder");
   check(!editor.needsSaveLocation() && !editor.hasUnsavedChanges(), "the copy is saved and has its own place");
   check(readSkeleton(shippedSkeleton) == before, "the example's files stay as they are");

   Editor reopened(folder);
   reopened.openProject(copy);
   check(reopened.hasProject() && (reopened.rig().findSlot("renamed_part") >= 0), "the copy holds the change");
   check(reopened.project().palette.colors().size() == editor.project().palette.colors().size(), "the copy keeps the example's palette");
}

// A new character starts with its own, neutral export settings, not those of an example character.
void testNewCharacterHasNeutralSettings(const Check& check)
{
   const auto folder = emptyTestFolder("new_character_settings");
   Editor editor(folder);
   editor.newCharacter();
   editor.saveCharacterAs(folder / "hero.json");
   std::ifstream in(folder / "hero.kinetik.json");
   const nlohmann::json saved = nlohmann::json::parse(in, nullptr, false);
   check(saved.is_object(), "the new character's project file is written");
   const std::string text = saved.dump();
   for (const char* example : {"player_", "spriteset.png", "grid_marker", "palette.json"})
   {
      check(!text.contains(example), std::string("a new character's settings do not name ") + example);
   }
}

// The live link's port and reach, and the recent files, are there again in the next session.
void testSettingsAreRemembered(const Check& check)
{
   const auto folder = emptyTestFolder("editor_settings");
   {
      Editor editor(folder);
      check(editor.userSettings().link == LinkSettings{}, "a first session starts with the default live link settings");
      LiveLinkPanel::setSettings(editor, {4321, true});
      editor.openProject(EXAMPLE_PROJECT_FILE);
   }
   Editor next(folder);
   check(next.userSettings().link == (LinkSettings{4321, true}), "the live link port and reach are remembered");
   check((next.recentFiles().size() == 1), "the recent files are kept in the settings folder");
   next.clearRecentFiles();
   check(Editor(folder).recentFiles().empty(), "a cleared list of recent files stays cleared");

   // Settings folders of earlier versions keep the recent files in a list of their own.
   const auto older = emptyTestFolder("editor_settings_older");
   std::ofstream(older / "kinetik_recent.txt") << EXAMPLE_PROJECT_FILE << '\n' << (older / "gone.kinetik.json").string() << '\n';
   check(
      Editor(older).recentFiles() == std::vector<std::string>{EXAMPLE_PROJECT_FILE},
      "the recent files of an earlier version are taken over, without the files that are gone"
   );
}

// Information fades from the status bar; an error stays until it is dismissed or replaced.
void testStatusMessages(const Check& check)
{
   using namespace std::chrono_literals;
   const auto start = StatusLog::Clock::now();
   const auto later = start + 60s;
   StatusLog log;
   log.add("Saved", false, start);
   check((log.visibility(start) == 1.0f) && (log.visibility(later) == 0.0f), "information fades after a few seconds");
   log.add("Saving failed", true, start);
   check(log.visibility(later) == 1.0f, "an error stays visible");
   log.dismiss();
   check(log.visibility(later) == 0.0f, "a dismissed error is hidden");
   log.add("Opened", false, later);
   check((log.recent().size() == 3) && (log.recent().front().text == "Opened"), "recent messages are kept, newest first");
   for (size_t i = 0; i < StatusLog::recentCount + 5; ++i)
   {
      log.add("message", false, later);
   }
   check(log.recent().size() == StatusLog::recentCount, "only the most recent messages are kept");

   Editor editor(emptyTestFolder("editor_status"));
   editor.openProject("no/such/project.kinetik.json");
   const StatusMessage* failed = editor.statusLog().latest();
   check((failed != nullptr) && failed->isError, "a failed open is shown as an error");
}

// The pixel preview is there for pixel art characters, and comes back when pixel art is chosen.
void testPixelPreviewFollowsPixelArt(const Check& check)
{
   Editor editor(emptyTestFolder("pixel_preview"));
   check(!editor.pixelPanel().isOpen(), "with no project open there is no pixel preview");
   editor.openProject(EXAMPLE_PROJECT_FILE);
   check(editor.pixelPanel().isOpen(), "the example character opens with the pixel preview");
   editor.newCharacter();
   check(!editor.pixelPanel().isOpen(), "a new character opens without the pixel preview");
   editor.followPixelOutput();
   check(!editor.pixelPanel().isOpen(), "and it stays away while there is no pixel art");
   findExporter("engine")->setChosen(editor.project().settings.exports, true);
   editor.followPixelOutput();
   check(editor.pixelPanel().isOpen(), "choosing a pixel art export brings the pixel preview back");
   editor.pixelPanel().setOpen(false);
   editor.followPixelOutput();
   check(!editor.pixelPanel().isOpen(), "the artist can close it again");
   editor.openProject(EXAMPLE_PROJECT_FILE);
   check(editor.pixelPanel().isOpen(), "opening a pixel art character shows it again");

   const auto folder = emptyTestFolder("pixel_preview_layers");
   Image part(8, 8);
   part.clear({200, 120, 60, 255});
   writeFile(folder / "hero.psd", photoshopFile(8, 8, {{"body", part}}, {}));
   Editor importing(emptyTestFolder("pixel_preview_import"));
   importing.importLayeredFile(folder / "hero.psd");
   check(importing.hasProject() && !importing.pixelPanel().isOpen(), "a character from a layered drawing opens without the pixel preview");
}
}  // namespace

void testEditor(const Check& check)
{
   testPixelPreviewFollowsPixelArt(check);
   testShortcutClashRules(check);
   testStatusMessages(check);
   testScriptedMouse(check);
   testSettingsAreRemembered(check);
   testExportRunsInTheBackground(check);
   testExportOnlyChosenAnimations(check);
   testShownSkinIsRemembered(check);
   testRenamedPartKeepsColorKeys(check);
   testTintBlackIsKeyed(check);
   testSaveAs(check);
   testSettingsChangesAreUndoable(check);
   testAskBeforeLosingChanges(check);
   testNewCharacterHasNeutralSettings(check);
   testExampleStaysUnchanged(check);
   Editor editor(emptyTestFolder("editor"));
   testEditorShortcuts(check, editor);
   testImporters(check, editor);
   testCopyAnimationsCommand(check, editor);
   testStageMenusNameCommands(check, editor);
   testLiveLinkSendsEdits(check, editor);
   testActOutRecording(check, editor);
   testLiveCameraRecording(check, editor);
   testAutoRigCommands(check);
}
