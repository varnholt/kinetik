#include <algorithm>
#include <cmath>
#include <string>

#include "check.h"
#include "core/cycle_tools.h"
#include "core/pose.h"
#include "core/project.h"
#include "core/slider.h"
#include "core/slider_edits.h"
#include "exporters/spine_runtime_exporter.h"
#include "io/spine_json.h"
#include "io/spine_skeleton_file.h"

namespace
{
constexpr int dial = 1;
constexpr int petal = 2;

bool near(double a, double b)
{
   return std::abs(a - b) < 1e-3;
}

// A dial and a petal next to each other; "open" turns the petal by 90 degrees over 10 frames and
// swaps and fades its picture. "idle" does nothing.
Project flower()
{
   Project project = Project::create(emptyTestFolder("sliders") / "flower.kinetik.json", "flower");
   Rig& rig = project.spine.rig;
   rig.bones = {{"root", -1, {0, 0}, 0, {1, 1}, 0, ""}, {"dial", 0, {50, 0}, 0, {1, 1}, 10, ""}, {"petal", 0, {0, 0}, 0, {1, 1}, 10, ""}};
   SlotData slot;
   slot.name = "petal";
   slot.bone = petal;
   slot.setupAttachment = "closed";
   rig.slots.push_back(slot);
   Animation open;
   open.name = "open";
   open.frameMilliseconds = 50;
   setKey(open.bones[petal].rotate, 0, 0.0);
   setKey(open.bones[petal].rotate, 10, 90.0);
   setKey(open.attachments[0], 0, AttachmentName("closed"));
   setKey(open.attachments[0], 5, AttachmentName("open"));
   setKey(open.colors[0], 0, Color{1, 1, 1, 1});
   setKey(open.colors[0], 10, Color{1, 1, 1, 0});
   Animation idle;
   idle.name = "idle";
   project.spine.animations = {open, idle};
   return project;
}

double petalTurn(const Rig& rig, const Pose& pose)
{
   return bakeIk(rig, pose, 0).bones[petal].rotation;
}
}  // namespace

void testSliders(const Check& check)
{
   Project project = flower();
   Rig& rig = project.spine.rig;
   const int slider = addSlider(project, "open");
   rig.sliders[slider].setup = {5, 1};
   const Animation& idle = project.spine.animations[1];
   check(near(petalTurn(rig, samplePose(rig, idle, 0)), 45), "a slider plays its animation under another one");
   rig.sliders[slider].setup.mix = 0.5;
   check(near(petalTurn(rig, setupPose(rig)), 22.5), "half the amount shows half the movement");

   Pose posed = setupPose(rig);
   posed.sliders[slider] = {10, 1};
   Animation keyed = idle;
   keyPose(rig, keyed, 4, posed, KeyScope::ChangedOnly);
   check(near(petalTurn(rig, samplePose(rig, keyed, 4)), 90), "a slider can be keyed");

   const Pose shown = withSliderPictures(rig, posed, solveWorld(rig, posed));
   check((shown.attachments[0] == "open") && near(shown.colors[0].a, 0), "a slider changes pictures and colours too");
   posed.sliders[slider].mix = 0;
   check(withSliderPictures(rig, posed, solveWorld(rig, posed)) == posed, "a slider turned off changes nothing");

   rig.sliders[slider].setup = {0, 1};
   driveSlider(rig.sliders[slider], rig, dial, BoneProperty::Rotate);
   check(near(petalTurn(rig, setupPose(rig)), 0), "a bone that starts to drive a slider does not make it jump");
   Pose turned = setupPose(rig);
   turned.bones[dial].rotation = 45;
   check(near(petalTurn(rig, turned), 45), "turning the bone moves the slider");
   turned.bones[dial].rotation = 200;
   check(near(petalTurn(rig, turned), 90), "past the end it holds the last frame");

   const OrderedJson current = toSpineJson(project.spine);
   check(current["skeleton"]["spine"].get<std::string>().starts_with("4.3"), "a character with sliders is saved as Spine 4.3");
   project.settings.exports.spineVersion = "4.2";
   std::vector<std::string> notes;
   const OrderedJson older = runtimeSkeleton(project, &notes);
   check(
      older["skeleton"]["spine"].get<std::string>().starts_with("4.2") && !older.contains("constraints") && (notes.size() == 1),
      "an export for Spine 4.2 leaves sliders out and says so"
   );
   std::string error;
   check(
      !saveSpineSkeleton(project.spine, emptyTestFolder("sliders_skel") / "a.skel", error) && !error.empty(), "so does a binary skeleton"
   );

   detachSlidersFromBone(project, dial);
   check(!rig.sliders[slider].isDrivenByBone(), "deleting the bone that drives a slider keeps the slider");
   setKey(project.spine.animations[1].sliders[slider].mix, 0, 1.0);
   removeSlidersOf(project, "open");
   check(
      rig.sliders.empty() && project.spine.animations[1].sliders.empty(),
      "deleting an animation deletes the sliders that play it, and their keys"
   );
}
