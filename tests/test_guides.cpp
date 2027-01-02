// The guides, walked through as an artist does it: each step has to notice that it was done.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <string>
#include <thread>

#include "check.h"
#include "core/cycle_tools.h"
#include "core/key_edits.h"
#include "core/retarget.h"
#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/guides.h"
#include "editor/rig_stage.h"
#include "editor/sway_properties.h"
#include "exporters/exporter_registry.h"

namespace
{
// Does one step's work and checks that the guide saw it and not before.
class Artist
{
public:
   Artist(const Check& check, Editor& editor, const std::string& guide) : _check(check), _editor(editor), _guide(guide)
   {
      _walk.start(editor, *guides::find(guide));
   }

   void does(const std::string& title, const std::function<void()>& work)
   {
      const std::string where = _guide + ": ";
      _check(!_walk.isFinished() && (_walk.step().title == title), where + "the step is " + title);
      if (_walk.isFinished() || (_walk.step().title != title))
      {
         return;
      }
      _check(!_walk.isStepDone(_editor), where + title + " is not done yet");
      work();
      _check(_walk.isStepDone(_editor), where + title + " is noticed");
      const int step = _walk.stepNumber();
      _walk.followArtist(_editor);
      if (_walk.stepNumber() == step)
      {
         _walk.next(_editor);  // a step that waits for Next
      }
   }

   void isAtTheEnd() const
   {
      _check(_walk.isFinished(), _guide + ": the last step leads to the ending");
   }

private:
   const Check& _check;
   Editor& _editor;
   std::string _guide;
   GuideWalk _walk;
};

const Example& exampleNamed(const Editor& editor, const std::string& name)
{
   return *std::ranges::find(editor.examples(), name, &Example::name);
}

void addAnimation(Editor& editor)
{
   editor.edit(
      "new animation",
      [&]
      {
         Animation added = newCycle("test_move", 8, frameMillisecondsAt(12));
         keyPose(editor.rig(), added, 0, setupPose(editor.rig()), KeyScope::Everything);
         editor.project().spine.animations.push_back(added);
      }
   );
   editor.selectAnimation(static_cast<int>(editor.project().spine.animations.size()) - 1);
}

// Moves a bone on the frame shown, as dragging a ring does.
void pose(Editor& editor, const std::string& bone)
{
   const int moved = editor.rig().findBone(bone);
   Pose changed = editor.pose();
   changed.bones[moved].position.x += 10;
   editor.beginEdit("pose");
   editor.applyPose(changed, {moved});
}

void testEveryGuideIsComplete(const Check& check)
{
   std::set<std::string> ids;
   const Editor editor(emptyTestFolder("guide_texts"));
   for (const guides::Guide& guide : guides::all())
   {
      check(ids.insert(guide.id).second, guide.id + " is the name of one guide only");
      check(guides::find(guide.id) == &guide, guide.id + " is found by its name");
      check(editor.findCommand(guides::commandName(guide)) != nullptr, guide.name + " is in the command palette");
      check(!guide.steps.empty() && !guide.ending.empty() && (guide.page.url != nullptr), guide.name + " has steps, an ending and a page");
      for (const guides::Step& step : guide.steps)
      {
         check(!step.title.empty() && !step.text.empty() && step.isDone, guide.name + ": a step says what to do and when it is done");
      }
   }
}

void testFirstAnimationGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_first"));
   editor.openExample(exampleNamed(editor, "ninja"));
   editor.isAutoKeyOn = false;
   Artist artist(check, editor, "first_animation");
   artist.does("Make a new animation", [&] { addAnimation(editor); });
   artist.does("Turn on Auto key", [&] { editor.isAutoKeyOn = true; });
   artist.does("Go to frame 2", [&] { editor.setFrame(2); });
   artist.does("Drag a hand", [&] { pose(editor, "ik_hand_front"); });
   artist.does("Go to frame 5", [&] { editor.setFrame(5); });
   artist.does("Make another pose", [&] { pose(editor, "ik_hand_front"); });
   artist.does("Play it", [&] { editor.togglePlay(); });
   artist.isAtTheEnd();
}

void testRigGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_rig"));
   editor.newCharacter();
   Artist artist(check, editor, "rig");  // Rig mode is on already, so that step is passed over
   artist.does("Add the pictures", [&] { guides::find("rig")->steps[1].shortcut.run(editor); });
   const auto bone = [&](const std::string& name) { return editor.rig().findBone(name); };
   const auto hang = [&](const std::string& name, const std::string& parent)
   { editor.editRig("attach", [&] { setParent(editor.project(), bone(name), bone(parent)); }); };
   check(bone("thigh_front") >= 0, "the sample pictures are the ninja's");
   artist.does(
      "Place a joint",
      [&]
      {
         const Vec2 from = setupWorldWithoutIk(editor.rig()).origin(bone("thigh_front"));
         editor.editRig("move joint", [&] { movePivot(editor.project().spine.rig, bone("thigh_front"), from + Vec2{0, 20}); });
      }
   );
   artist.does("Hang it on the body", [&] { hang("thigh_front", "torso"); });
   artist.does(
      "Do the same with the other parts",
      [&]
      {
         for (const char* part : {"thigh_back", "head", "scarf", "upperarm_front", "upperarm_back"})
         {
            hang(part, "torso");
         }
         for (const std::string side : {"_front", "_back"})
         {
            hang("shin" + side, "thigh" + side);
            hang("boot" + side, "shin" + side);
            hang("forearm" + side, "upperarm" + side);
            hang("hand" + side, "forearm" + side);
         }
      }
   );
   artist.does("Put the parts in order", [&] { editor.editRig("order", [&] { moveInDrawOrder(editor.project(), 0, 5); }); });
   artist.does(
      "Mark the hands and feet",
      [&]
      {
         editor.selectBone(bone("hand_front"));
         editor.runCommand("Hand or foot: set up IK for the selected part");
      }
   );
   artist.does("Leave Rig mode", [&] { editor.toggleRigMode(); });
   artist.does("Make a new animation", [&] { addAnimation(editor); });
   artist.does("Take the first pose", [&] { pose(editor, "torso"); });
   artist.isAtTheEnd();
}

bool isInCell(Editor& editor, const std::string& bone)
{
   const Vec2 at = setupWorldWithoutIk(editor.rig()).origin(editor.rig().findBone(bone));
   const PixelSettings& pixel = editor.project().settings.pixel;
   const double x = pixel.cell.origin.x + (at.x / pixel.scale);
   const double y = pixel.cell.origin.y - (at.y / pixel.scale);
   return (x > 0) && (x < pixel.cell.width) && (y > 0) && (y < pixel.cell.height);
}

// Outside Rig mode, whatever lies past the sprite cell is cut off.
void testNewCharacterIsNotCutOff(const Check& check)
{
   Editor editor(emptyTestFolder("guide_cell"));
   editor.newCharacter();
   editor.toggleRigMode();
   check(editor.project().settings.pixel.cell == CellLayout{}, "a character without pictures keeps the usual cell");
   editor.toggleRigMode();
   guides::find("rig")->steps[1].shortcut.run(editor);
   check(!isInCell(editor, "head"), "the sample head starts outside the usual cell");
   editor.toggleRigMode();
   check(isInCell(editor, "head") && isInCell(editor, "boot_back"), "leaving Rig mode fits the cell around the character");

   const auto moveHeadUp = [&]
   {
      editor.toggleRigMode();
      editor.editRig("move", [&] { editor.project().spine.rig.bones[editor.rig().findBone("head")].position.y += 2000; });
      editor.toggleRigMode();
   };
   moveHeadUp();
   check(isInCell(editor, "head"), "the cell keeps following a character that is still being built");
   editor.undo();
   check(!isInCell(editor, "head"), "fitting the cell can be undone");

   const CellLayout chosen{100, 90, {50, 80}};
   editor.editSettings("cell", [&] { editor.project().settings.pixel.cell = chosen; });
   moveHeadUp();
   check(editor.project().settings.pixel.cell == chosen, "a cell chosen by hand stays");

   editor.editSettings("cell", [&] { editor.project().settings.pixel.cell = {}; });
   addAnimation(editor);
   moveHeadUp();
   check(editor.project().settings.pixel.cell == CellLayout{}, "a character with animations keeps its cell");
}

// The legs are put together below the torso, so nothing else may lie there yet: new parts are
// drawn in the order they came, and a leg would hide an arm that is still to be placed.
void testSampleLeavesRoomForTheLegs(const Check& check)
{
   Editor editor(emptyTestFolder("guide_sample"));
   editor.newCharacter();
   guides::find("rig")->steps[1].shortcut.run(editor);
   const WorldPose world = setupWorldWithoutIk(editor.rig());
   const auto middle = [&](const std::string& part) { return world.origin(editor.rig().findBone(part)); };
   const auto halfWidth = [&](const std::string& part) { return editor.project().image(part)->width / 2.0; };
   for (const std::string side : {"_front", "_back"})
   {
      for (const std::string part : {"upperarm", "forearm", "hand"})
      {
         const std::string arm = part + side;
         const bool isBelow = middle(arm).y <= middle("torso").y;
         const bool isBeside = std::abs(middle(arm).x - middle("torso").x) > (halfWidth(arm) + halfWidth("torso"));
         check(!isBelow || isBeside, arm + " does not lie where the legs go");
      }
   }
   check(middle("head").y > middle("torso").y, "the head starts above the torso");
}

void testTinyPartsCanBeGrabbed(const Check& check)
{
   for (const float length : {18.0f, 35.0f, 60.0f, 200.0f})
   {
      const HandleReach reach = handleReach(length);
      const float free = length - reach.joint - reach.tip;
      check(free >= (length / 3), "a third of a " + std::to_string(static_cast<int>(length)) + " pixel bone is left to drag the part by");
   }
   check(handleReach(200).joint == handleReach(100).joint, "the handles of long bones do not grow further");
   check(handleReach(0).joint == handleReach(200).joint, "a bone without a length keeps a full size joint");
}

void testJointGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_joint"));
   editor.openExample(exampleNamed(editor, "ninja"));
   Artist artist(check, editor, "joint");
   artist.does("Turn on Rig mode", [&] { editor.toggleRigMode(); });
   artist.does("Pick what you want to move", [&] { editor.selectBone(0); });
   artist.does("Drag its dot or cross", [&] { editor.editRig("move root", [&] { movePivot(editor.project().spine.rig, 0, {12, 5}); }); });
   artist.does("Leave Rig mode", [&] { editor.toggleRigMode(); });
   artist.isAtTheEnd();
}

void testWalkGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_walk"));
   editor.openExample(exampleNamed(editor, "ninja"));
   Artist artist(check, editor, "walk");
   artist.does(
      "Copy a walk from another character",
      [&]
      {
         const auto source = Project::open(exampleNamed(editor, "storm_mage").projectFile);
         const auto walk = std::ranges::find(source->spine.animations, "walk", &Animation::name);
         const BoneMapping mapping = matchBones(source->spine.rig, editor.rig(), {});
         const RetargetResult result = retargetAnimations(source->spine.rig, {*walk}, editor.rig(), mapping);
         editor.edit(
            "copy", [&] { *std::ranges::find(editor.project().spine.animations, "walk", &Animation::name) = result.animations.front(); }
         );
      }
   );
   artist.does("Play it", [&] { editor.togglePlay(); });  // one is open already
   artist.does(
      "Stop on a frame to change",
      [&]
      {
         editor.togglePlay();
         editor.setFrame(3);
      }
   );
   artist.does("Make it your own", [&] { pose(editor, "pelvis"); });
   artist.isAtTheEnd();
}

void testSwayGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_sway"));
   editor.openExample(exampleNamed(editor, "ninja"));
   const int scarf = editor.rig().findBone("scarf_low_1");
   editor.selectBone(scarf);
   editor.runCommand(swayCommand::remove);
   editor.selectBone(-1);
   editor.selectAnimation(-1);
   Artist artist(check, editor, "sway");
   artist.does("Pick where it is attached", [&] { editor.selectBone(scarf); });
   artist.does("Let it sway", [&] { editor.runCommand(swayCommand::add); });
   artist.does("Open an animation", [&] { editor.selectAnimation(0); });
   artist.does("Play it", [&] { editor.togglePlay(); });
   artist.does(
      "Try the styles", [&] { editor.edit("style", [&] { editor.project().spine.rig.physicsConstraints.back().setup.damping *= 0.5; }); }
   );
   artist.isAtTheEnd();
}

void testExportGuide(const Check& check)
{
   Editor editor(emptyTestFolder("guide_export"));
   editor.openExample(exampleNamed(editor, "ninja"));
   Artist artist(check, editor, "export");
   artist.does("Save it first", [&] { editor.saveCharacterAs(emptyTestFolder("guide_export_copy") / "mine"); });
   auto& exports = editor.project().settings.exports;
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(exports, exporter->id() == "spine");
   }
   artist.does(
      "Export it",
      [&]
      {
         editor.exportOnly({"idle"});
         const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
         while (editor.isExporting() && (std::chrono::steady_clock::now() < end))
         {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
         }
         editor.updateExport();
      }
   );
   artist.isAtTheEnd();
}

void testGuidesOpenWhatTheyNeed(const Check& check)
{
   Editor editor(emptyTestFolder("guide_opens"));
   editor.startGuide(*guides::find("joint"));
   check(editor.hasProject() && (editor.rig().findBone("scarf_low_1") >= 0), "with no character open, a guide opens the ninja");
   editor.edit("rename", [&] { editor.project().spine.rig.bones.back().name = "mine"; });
   editor.startGuide(*guides::find("sway"));
   check((editor.rig().findBone("mine") >= 0) && !editor.isAskingAboutUnsavedChanges(), "with one open, the guide works on that one");
   editor.startGuide(*guides::find("rig"));
   check(editor.isAskingAboutUnsavedChanges(), "a guide that starts a new character asks about unsaved changes first");
   editor.answerUnsavedChanges(UnsavedChangesAnswer::Cancel);
   check(editor.rig().findBone("mine") >= 0, "and Cancel keeps the character");
   editor.startGuide(*guides::find("rig"));
   editor.answerUnsavedChanges(UnsavedChangesAnswer::Discard);
   check(editor.rig().slots.empty() && editor.isRigMode(), "the rigging guide begins with an empty character in Rig mode");
}
}  // namespace

void testGuides(const Check& check)
{
   testEveryGuideIsComplete(check);
   testFirstAnimationGuide(check);
   testRigGuide(check);
   testNewCharacterIsNotCutOff(check);
   testSampleLeavesRoomForTheLegs(check);
   testTinyPartsCanBeGrabbed(check);
   testJointGuide(check);
   testWalkGuide(check);
   testSwayGuide(check);
   testExportGuide(check);
   testGuidesOpenWhatTheyNeed(check);
}
