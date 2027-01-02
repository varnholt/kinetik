#include "editor/guides.h"

#include <algorithm>
#include <array>

#include <IconsFontAwesome6.h>

#include "core/rig_building.h"
#include "editor/animations_panel.h"
#include "editor/copy_animations_dialog.h"
#include "editor/editor.h"
#include "editor/export_dialog.h"
#include "editor/guide_marks.h"
#include "editor/new_cycle_dialog.h"
#include "editor/properties_panel.h"
#include "editor/rig_panel.h"
#include "editor/timeline_panel.h"

namespace
{
using guides::Before;
using guides::Guide;
using guides::Step;
using Leaves = guides::Step::Leaves;

constexpr const char* ninja = "ninja";
constexpr const char* walker = "storm_mage";  // whose walk the walking guide lends

const Example* exampleNamed(Editor& editor, std::string_view name)
{
   const auto it = std::ranges::find(editor.examples(), name, &Example::name);
   return (it != editor.examples().end()) ? &*it : nullptr;
}

// --- how the steps notice that they are done --------------------------------------------------

bool hasNewAnimation(const Before& before, Editor& editor)
{
   return editor.project().spine.animations.size() > before.animations.size();
}

bool hasNewParts(const Before& before, Editor& editor)
{
   return editor.rig().slots.size() > before.rig.slots.size();
}

bool isOnAnotherFrame(const Before& before, Editor& editor)
{
   return !editor.isPlaying() && (editor.animation() != nullptr) && (editor.frame() != before.frame);
}

// The bones, hands or feet of the open animation were keyed differently.
bool isPosed(const Before& before, Editor& editor)
{
   const Animation* now = editor.animation();
   if (now == nullptr)
   {
      return false;
   }
   const size_t index = static_cast<size_t>(editor.animationIndex());
   return (index < before.animations.size()) &&
          ((before.animations[index].bones != now->bones) || (before.animations[index].ik != now->ik));
}

bool isPlaying(const Before&, Editor& editor)
{
   return editor.isPlaying();
}

bool isBonePicked(const Before&, Editor& editor)
{
   return editor.selectedBone() >= 0;
}

bool hasSameBones(const Rig& a, const Rig& b)
{
   return a.bones.size() == b.bones.size();
}

// What is fixed to `bone`, seen from the bone: its pictures and the bones that hang on it.
bool isHeldDifferently(const Rig& before, const Rig& now, int bone)
{
   for (size_t slot = 0; slot < std::min(before.slots.size(), now.slots.size()); ++slot)
   {
      if ((now.slots[slot].bone == bone) && (before.slots[slot].attachments != now.slots[slot].attachments))
      {
         return true;
      }
   }
   for (size_t child = 0; child < now.bones.size(); ++child)
   {
      if ((now.bones[child].parent == bone) && (before.bones[child].position != now.bones[child].position))
      {
         return true;
      }
   }
   return false;
}

// A joint was placed: the bone is elsewhere while what it carries stayed on its spot.
bool isJointMoved(const Before& before, Editor& editor)
{
   const Rig& now = editor.rig();
   if (!hasSameBones(before.rig, now))
   {
      return false;
   }
   for (int bone = 0; bone < static_cast<int>(now.bones.size()); ++bone)
   {
      if ((before.rig.bones[bone].position != now.bones[bone].position) && isHeldDifferently(before.rig, now, bone))
      {
         return true;
      }
   }
   return false;
}

bool isHungElsewhere(const Before& before, Editor& editor)
{
   const Rig& now = editor.rig();
   return std::ranges::any_of(
      now.bones,
      [&](const BoneData& bone)
      {
         const int old = before.rig.findBone(bone.name);
         if ((old < 0) || (before.rig.bones[old].parent < 0) || (bone.parent < 0))
         {
            return false;
         }
         return before.rig.bones[before.rig.bones[old].parent].name != now.bones[bone.parent].name;
      }
   );
}

// Every part hangs on the body: only one bone, the body itself, is left on the root.
bool isBodyTogether(const Before&, Editor& editor)
{
   const Rig& rig = editor.rig();
   int loose = 0;
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      const int parent = rig.bones[bone].parent;
      const bool isOnRoot = (parent >= 0) && (rig.bones[parent].parent < 0);
      loose += (isOnRoot && !rig.isIkTarget(bone)) ? 1 : 0;
   }
   return loose == 1;
}

bool isOrderChanged(const Before& before, Editor& editor)
{
   return !std::ranges::equal(before.rig.slots, editor.rig().slots, {}, &SlotData::name, &SlotData::name);
}

bool hasHandsOrFeet(const Before&, Editor& editor)
{
   return !editor.rig().ikConstraints.empty();
}

bool doesPickedBoneSway(const Before&, Editor& editor)
{
   return (editor.selectedBone() >= 0) && (editor.rig().physicsConstraintOn(editor.selectedBone()) >= 0);
}

bool isSwayTuned(const Before& before, Editor& editor)
{
   return before.rig.physicsConstraints != editor.rig().physicsConstraints;
}

bool isExported(const Before& before, Editor& editor)
{
   return editor.finishedExports() > before.finishedExports;
}

// --- steps several guides share ---------------------------------------------------------------

Step enterRigMode()
{
   return {
      .title = "Turn on Rig mode",
      .text = "Click Rig in the toolbar. Rig mode is where a character is built; outside it, you animate.",
      .marks = {"toolbar:rig"},
      .isDone = [](const Before&, Editor& editor) { return editor.isRigMode(); },
      .isNeedless = [](Editor& editor) { return editor.isRigMode(); },
   };
}

Step leaveRigMode()
{
   return {
      .title = "Leave Rig mode",
      .text =
         "Click Leave Rig mode in the Rig tab, or Rig in the toolbar. Now posing makes an animation instead of changing the "
         "character.",
      .marks = {"rig:leave", "toolbar:rig"},
      .isDone = [](const Before&, Editor& editor) { return !editor.isRigMode(); },
      .isNeedless = [](Editor& editor) { return !editor.isRigMode(); },
   };
}

Step newAnimation()
{
   return {
      .title = "Make a new animation",
      .text = "Click the plus above the animation list on the left. In the window that opens, click Create.",
      .inDialog = {NewCycleDialog::windowName, "The values are fine as they are: click Create."},
      .marks = {"animations:new", "new animation:create"},
      .panel = AnimationsPanel::windowName,
      .isDone = hasNewAnimation,
   };
}

Step pickAnimation()
{
   return {
      .title = "Open an animation",
      .text = "Click one in the list on the left.",
      .marks = {"animations:list"},
      .panel = AnimationsPanel::windowName,
      .isDone = [](const Before&, Editor& editor) { return editor.animation() != nullptr; },
      .isNeedless = [](Editor& editor) { return (editor.animation() != nullptr) || editor.project().spine.animations.empty(); },
   };
}

Step turnOnAutoKey()
{
   return {
      .title = "Turn on Auto key",
      .text = "Click Auto key in the toolbar so it turns red. Then every pose you make is kept on the frame you are on.",
      .marks = {"toolbar:auto key"},
      .isDone = [](const Before&, Editor& editor) { return editor.isAutoKeyOn; },
      .isNeedless = [](Editor& editor) { return editor.isAutoKeyOn; },
   };
}

Step goToFrame(const std::string& title, const std::string& text)
{
   return {
      .title = title,
      .text = text,
      .marks = {"timeline:frames"},
      .panel = TimelinePanel::windowName,
      .isDone = isOnAnotherFrame,
   };
}

Step play(const std::string& text)
{
   return {
      .title = "Play it",
      .text = text,
      .marks = {"timeline:play"},
      .panel = TimelinePanel::windowName,
      .isDone = isPlaying,
      .isNeedless = [](Editor& editor) { return editor.project().spine.animations.empty(); },
   };
}

// --- the guides -------------------------------------------------------------------------------

Guide firstAnimation()
{
   return {
      .id = "first_animation",
      .group = "New here?",
      .name = "Make a first animation",
      .about = "A small move in a few minutes. Opens the ninja example.",
      .icon = ICON_FA_GRADUATION_CAP,
      .opens = Guide::Opens::Ninja,
      .steps =
         {
            newAnimation(),
            turnOnAutoKey(),
            goToFrame(
               "Go to frame 2",
               "Click frame 2 in the timeline. Frame 0 holds the resting pose, and so does the end: the move loops by itself."
            ),
            {.title = "Drag a hand",
             .text = "On the stage, drag one of the orange rings at the hands and feet. The arm or leg follows.",
             .isDone = isPosed},
            goToFrame("Go to frame 5", "Click frame 5. Kinetik draws the frames between your poses."),
            {.title = "Make another pose",
             .text = "Drag the ring somewhere else, and the other hand or a foot too if you like.",
             .isDone = isPosed},
            play("Press the play button below the stage, or Space. Something looks off? Stop, go to that frame and drag again."),
         },
      .ending = "That is an animation: a few poses, and Kinetik fills in the rest. Ctrl+S saves your own copy of the ninja.",
      .page = help_pages::firstAnimation,
   };
}

// The pictures of the rigging tutorial: the ninja without the parts that are extra work.
void addSampleParts(Editor& editor)
{
   // In rows of four, as they are laid out: nothing but leg parts lies below the torso, where the
   // legs are put together. The third column keeps the head clear of the badge in the stage's corner.
   // clang-format off
   static constexpr std::array names{
      "upperarm_back", "upperarm_front", "head", "scarf",
      "forearm_front", "forearm_back", "torso", "hand_front",
      "hand_back", "shin_front", "thigh_front", "thigh_back",
      "shin_back", "boot_front", "boot_back"
   };
   // clang-format on
   const Example* example = exampleNamed(editor, ninja);
   if (example == nullptr)
   {
      editor.showError("The ninja example is missing next to Kinetik");
      return;
   }
   std::vector<std::filesystem::path> files;
   for (const char* name : names)
   {
      files.push_back(example->folder / "parts" / (std::string(name) + ".png"));
   }
   editor.addParts(files, editor.stageMiddle());
}

Guide rigCharacter()
{
   return {
      .id = "rig",
      .group = "Build a character",
      .name = "Rig my own character",
      .about = "From loose pictures to a character you can pose. Starts a new one.",
      .icon = ICON_FA_PERSON_RAYS,
      .opens = Guide::Opens::NewCharacter,
      .steps =
         {
            enterRigMode(),
            {.title = "Add the pictures",
             .text = "Drop your PNG pictures onto the stage, one per body part, or click Add images as parts. No pictures yet? Take "
                     "the ninja's.",
             .marks = {"rig:add"},
             .panel = RigPanel::windowName,
             .isDone = hasNewParts,
             .shortcut = {"Use the ninja's pictures", addSampleParts}},
            {.title = "Place a joint",
             .text = "Click a part, for example a thigh. Then drag its round dot to the point it turns around, here the hip. The "
                     "picture stays where it is.",
             .panel = RigPanel::windowName,
             .isDone = isJointMoved,
             .leaves = Leaves::WhenAsked},
            {.title = "Hang it on the body",
             .text = "Drag the part by its picture until its dot lies on the body. The body lights up green: let go. Dropped on the "
                     "wrong part? Pick the right one under Hangs on.",
             .marks = {"rig:hangs on"},
             .panel = RigPanel::windowName,
             .isDone = isHungElsewhere},
            {.title = "Do the same with the other parts",
             .text = "From the middle outwards: head and thighs on the body, shins on the thighs, feet on the shins, and the arms the "
                     "same way. Place each dot first, then drop the part.",
             .panel = RigPanel::windowName,
             .isDone = isBodyTogether,
             .leaves = Leaves::WhenAsked},
            {.title = "Put the parts in order",
             .text = "In the list Parts, front to back, drag a name up to draw it in front and down to draw it behind.",
             .marks = {"rig:parts"},
             .panel = RigPanel::windowName,
             .isDone = isOrderChanged,
             .leaves = Leaves::WhenAsked},
            {.title = "Mark the hands and feet",
             .text = "Click a hand, then Hand or foot in the Rig tab. Do this for both hands and both feet. Each gets an orange ring. The "
                     "button stays grey until the part hangs below two others, like hand, forearm, upper arm.",
             .marks = {"rig:hand or foot"},
             .panel = RigPanel::windowName,
             .isDone = hasHandsOrFeet,
             .leaves = Leaves::WhenAsked},
            leaveRigMode(),
            newAnimation(),
            turnOnAutoKey(),
            {.title = "Take the first pose",
             .text = "Drag the orange rings on the stage. Arms and legs follow.",
             .isDone = isPosed,
             .leaves = Leaves::WhenAsked},
         },
      .ending = "Your character can be posed. Press Ctrl+S to choose where to keep it. Next, make it walk or make its hair sway.",
      .page = help_pages::rigging,
   };
}

Guide moveJoint()
{
   return {
      .id = "joint",
      .group = "Build a character",
      .name = "Move a joint or the root bone",
      .about = "Change the point a part turns around, without moving the picture",
      .icon = ICON_FA_CROSSHAIRS,
      .steps =
         {
            enterRigMode(),
            {.title = "Pick what you want to move",
             .text = "Click a part on the stage for its joint. For the root bone, click the blue cross near the feet, or root at the top "
                     "of the Skeleton list.",
             .marks = {"rig:skeleton"},
             .panel = RigPanel::windowName,
             .isDone = isBonePicked},
            {.title = "Drag its dot or cross",
             .text = "Drag the round dot of a part, or the cross of the root, to where you want it. The character stays where it is. The "
                     "root can also be typed in: its Position is in the Rig tab.",
             .marks = {"rig:position"},
             .panel = RigPanel::windowName,
             .isDone = isJointMoved,
             .leaves = Leaves::WhenAsked},
            leaveRigMode(),
         },
      .ending = "Your animations use the new joint from now on. Play one to check it; Ctrl+Z takes the change back.",
      .page = help_pages::rigging,
   };
}

Guide walk()
{
   return {
      .id = "walk",
      .group = "Bring it to life",
      .name = "Make it walk",
      .about = "Borrow a finished walk and fit it to your character",
      .icon = ICON_FA_PERSON_WALKING,
      .steps =
         {
            leaveRigMode(),
            {.title = "Copy a walk from another character",
             .text = "Click the button with two people above the animation list, and choose a character that walks. Or press the button "
                     "below for the storm mage's walk. Then click Copy animations.",
             .inDialog =
                {CopyAnimationsDialog::windowName,
                 "Under Animations, untick everything except the walk. Watch it on your character, then click Copy animations."},
             .marks = {"animations:copy", "copy:list", "copy:apply"},
             .panel = AnimationsPanel::windowName,
             .isDone = [](const Before& before, Editor& editor) { return editor.project().spine.animations != before.animations; },
             .shortcut =
                {"Use the storm mage's walk",
                 [](Editor& editor)
                 {
                    if (const Example* example = exampleNamed(editor, walker))
                    {
                       editor.openCopyAnimations(example->projectFile);
                    }
                 }}},
            pickAnimation(),
            play("Press the play button below the stage, or Space. Watch the feet and the knees."),
            turnOnAutoKey(),
            goToFrame("Stop on a frame to change", "Press Space to stop, then click the frame that looks wrong in the timeline."),
            {.title = "Make it your own",
             .text = "Drag a hand, a foot or the hips on the stage. Give a heavy character bigger arm swings, a tired one a lower head. "
                     "Play again to check.",
             .isDone = isPosed,
             .leaves = Leaves::WhenAsked},
         },
      .ending = "Your character walks. The tutorial shows how to pose a walk from nothing, with the four poses every walk has.",
      .page = help_pages::walking,
   };
}

Guide sway()
{
   return {
      .id = "sway",
      .group = "Bring it to life",
      .name = "Make hair or cloth sway",
      .about = "Hair, scarves, capes and tails that swing by themselves",
      .icon = ICON_FA_WIND,
      .steps =
         {
            leaveRigMode(),
            {.title = "Pick where it is attached",
             .text = "On the stage, click the first bone of the hair, scarf or tail: the one next to the body. On the ninja, that is the "
                     "start of her scarf.",
             .isDone = isBonePicked,
             .leaves = Leaves::WhenAsked},
            {.title = "Let it sway",
             .text = "Click Sway in the Properties panel. This bone and the ones after it now swing behind the movement. No Sway button? "
                     "Then it sways already, or a hand or foot moves it: pick another bone.",
             .marks = {"sway:start", "sway:strands"},
             .panel = PropertiesPanel::windowName,
             .isDone = doesPickedBoneSway},
            pickAnimation(),
            play("It sways while an animation plays. Press the play button below the stage, or Space."),
            {.title = "Try the styles",
             .text = "Pick one under Sway in the Properties panel: Soft hair, Stiff cloth, Heavy chain or Bouncy. The sliders below "
                     "fine-tune it while it plays.",
             .marks = {"sway:styles"},
             .panel = PropertiesPanel::windowName,
             .isDone = isSwayTuned,
             .leaves = Leaves::WhenAsked},
         },
      .ending = "It sways in every animation and in every export, without a single key from you.",
      .page = help_pages::swaying,
   };
}

Guide exportForGame()
{
   return {
      .id = "export",
      .group = "Use it",
      .name = "Get it into my game",
      .about = "Which files to export, and how",
      .icon = ICON_FA_GAMEPAD,
      .steps =
         {
            {.title = "Save it first",
             .text = "Press Ctrl+S, or File > Save, and choose where to keep your character. The exported files go next to it.",
             .isDone = [](const Before&, Editor& editor) { return !editor.needsSaveLocation(); },
             .isNeedless = [](Editor& editor) { return !editor.needsSaveLocation(); }},
            {.title = "Export it",
             .text = "Click Export at the top right and pick the files your game reads.",
             .inDialog =
                {ExportDialog::windowName,
                 "Under Files, choose Game runtime if your engine plays Spine files, Pixel art sheet for a sprite sheet, or PNG frames for "
                 "anything else. Then click Export."},
             .marks = {"toolbar:export", "export:presets", "export:start"},
             .isDone = isExported},
         },
      .ending =
         "The files are in the folder you saw in the window; Show folder there opens it. After a change, export again: the same "
         "files are written anew.",
      .page = help_pages::exporting,
   };
}
}  // namespace

guides::Before guides::noteState(Editor& editor)
{
   if (!editor.hasProject())
   {
      return {};
   }
   return {editor.rig(), editor.project().spine.animations, editor.frame(), editor.finishedExports()};
}

const std::vector<guides::Guide>& guides::all()
{
   static const std::vector<Guide> every{firstAnimation(), rigCharacter(), moveJoint(), walk(), sway(), exportForGame()};
   return every;
}

const guides::Guide* guides::find(std::string_view id)
{
   const auto it = std::ranges::find(all(), id, &Guide::id);
   return (it != all().end()) ? &*it : nullptr;
}

std::string guides::commandName(const Guide& guide)
{
   return "Show me: " + guide.name;
}

void GuideWalk::start(Editor& editor, const guides::Guide& guide)
{
   _guide = &guide;
   enter(editor, 0);
}

void GuideWalk::stop()
{
   _guide = nullptr;
   _before = {};
   guide_marks::want({});
}

bool GuideWalk::isFinished() const
{
   return isRunning() && (_step >= _guide->steps.size());
}

bool GuideWalk::isStepDone(Editor& editor) const
{
   return isRunning() && !isFinished() && editor.hasProject() && step().isDone(_before, editor);
}

void GuideWalk::next(Editor& editor)
{
   enter(editor, _step + 1);
}

void GuideWalk::followArtist(Editor& editor)
{
   if (isStepDone(editor) && (step().leaves == Leaves::WhenDone))
   {
      next(editor);
   }
}

void GuideWalk::enter(Editor& editor, size_t step)
{
   _step = step;
   while ((_step < _guide->steps.size()) && editor.hasProject() && _guide->steps[_step].isNeedless &&
          _guide->steps[_step].isNeedless(editor))
   {
      ++_step;
   }
   _before = guides::noteState(editor);
   if (isFinished())
   {
      guide_marks::want({});
      return;
   }
   guide_marks::want(this->step().marks);
   if (this->step().panel != nullptr)
   {
      editor.bringToFront(this->step().panel);
   }
}
