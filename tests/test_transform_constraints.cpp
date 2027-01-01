#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/cycle_tools.h"
#include "core/pose.h"
#include "core/rig_building.h"
#include "core/transform_constraint_edits.h"
#include "io/spine_43.h"
#include "io/spine_json.h"
#include "io/spine_skeleton_file.h"

namespace
{
constexpr int root = 0;
constexpr int follower = 1;
constexpr int leader = 2;
constexpr int child = 3;

bool near(double a, double b, double tolerance = 1e-6)
{
   return std::abs(a - b) <= tolerance;
}

bool near(Vec2 a, Vec2 b, double tolerance = 1e-6)
{
   return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance);
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = emptyTestFolder("transform_constraints") / name;
   std::ofstream(path) << text;
   return path;
}

// A root, a follower bone at the origin, a leader bone at (100, 0) turned `leaderDegrees` and
// scaled `leaderScale`, and a child 10 along the follower. The follower copies the leader.
Rig followingRig(const TransformConstraintData& settings, double leaderDegrees = 90, Vec2 leaderScale = {2, 2})
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"follower", root, {0, 0}, 0, {1, 1}, 10, ""});
   rig.bones.push_back({"leader", root, {100, 0}, leaderDegrees, leaderScale, 10, ""});
   rig.bones.push_back({"child", follower, {10, 0}, 0, {1, 1}, 5, ""});
   TransformConstraintData constraint = settings;
   constraint.name = "follow";
   constraint.bones = {follower};
   constraint.target = leader;
   rig.transformConstraints.push_back(constraint);
   return rig;
}

WorldPose solved(const Rig& rig)
{
   return solveWorld(rig, setupPose(rig));
}

void testWorldMode(const Check& check)
{
   const WorldPose world = solved(followingRig({}));
   check(near(world.origin(follower), {100, 0}), "a transform constraint moves the bone onto its target");
   check(near(world.bones[follower].applyToDirection({1, 0}), {0, 2}), "it takes the target's rotation and scale");
   check(near(world.origin(child), {100, 20}), "children follow the constrained bone");

   TransformConstraintData halfTurn;
   halfTurn.setup = {.rotate = 0.5, .x = 0, .y = 0, .scaleX = 0, .scaleY = 0, .shearY = 0};
   const WorldPose half = solved(followingRig(halfTurn));
   check(
      near(directionDegrees(half.bones[follower].applyToDirection({1, 0})), 45) && near(half.origin(follower), {0, 0}),
      "a rotate mix of one half turns the bone half way and leaves the rest"
   );

   TransformConstraintData shifted;
   shifted.offset = {10, 0};
   shifted.offsetRotation = -90;
   const WorldPose offsetWorld = solved(followingRig(shifted));
   check(near(offsetWorld.origin(follower), {100, 20}), "the position offset lies in the target's space");
   check(near(directionDegrees(offsetWorld.bones[follower].applyToDirection({1, 0})), 0), "the rotation offset adds to the target's");

   TransformConstraintData relative;
   relative.isRelative = true;
   Rig relativeRig = followingRig(relative, 30, {1, 1});
   relativeRig.bones[follower].position = {5, 0};
   relativeRig.bones[follower].rotation = 10;
   const WorldPose added = solved(relativeRig);
   check(
      near(added.origin(follower), {105, 0}) && near(directionDegrees(added.bones[follower].applyToDirection({1, 0})), 40),
      "relative world mode adds the target's position and rotation to the bone's"
   );
}

void testLocalMode(const Check& check)
{
   TransformConstraintData local;
   local.isLocal = true;
   Rig rig = followingRig(local, 30, {1, 1});
   rig.bones[leader].position = {5, 5};
   const Pose baked = bakeIk(rig, setupPose(rig));
   check(near(baked.bones[follower].position, {5, 5}) && near(baked.bones[follower].rotation, 30), "local mode copies the target's values");

   rig.bones[follower].scale = {2, 2};
   // The Spine runtimes divide the blended scale by the bone's own: (2 + (1 - 2)) / 2.
   check(near(bakeIk(rig, setupPose(rig)).bones[follower].scale.x, 0.5), "local mode scales as the Spine runtimes do");

   TransformConstraintData localAdd;
   localAdd.isLocal = true;
   localAdd.isRelative = true;
   Rig addRig = followingRig(localAdd, 30, {1, 1});
   addRig.bones[leader].position = {5, 5};
   addRig.bones[follower].position = {1, 1};
   addRig.bones[follower].rotation = 10;
   const Pose added = bakeIk(addRig, setupPose(addRig));
   check(
      near(added.bones[follower].position, {6, 6}) && near(added.bones[follower].rotation, 40),
      "relative local mode adds the target's values"
   );
}

// Adding a constraint in the editor keeps the bone in place; turning the target then turns it.
void testKeepInPlace(const Check& check)
{
   for (const bool isLocal : {false, true})
   {
      for (const bool isRelative : {false, true})
      {
         Project project;
         project.spine.rig = followingRig({});
         project.spine.rig.transformConstraints.clear();
         const WorldPose before = solved(project.spine.rig);
         const int constraint = addTransformConstraint(project, follower, leader);
         TransformConstraintData& data = project.spine.rig.transformConstraints[constraint];
         data.isLocal = isLocal;
         data.isRelative = isRelative;
         keepInPlace(data, project.spine.rig);
         const WorldPose after = solved(project.spine.rig);
         const std::string mode = std::string(isLocal ? "local" : "world") + (isRelative ? " relative" : " absolute");
         check(
            near(after.origin(follower), before.origin(follower), 1e-6) &&
               near(after.bones[follower].applyToDirection({1, 0}), before.bones[follower].applyToDirection({1, 0}), 1e-6),
            "a new " + mode + " transform constraint keeps the bone where it is"
         );
         Pose turned = setupPose(project.spine.rig);
         turned.bones[leader].rotation += 20;
         const double degrees = directionDegrees(solveWorld(project.spine.rig, turned).bones[follower].applyToDirection({1, 0}));
         check(near(degrees, 20, 1e-6), "the " + mode + " constrained bone turns with its target");
      }
   }

   Project project;
   project.spine.rig = followingRig({});
   project.spine.animations.push_back({});
   project.spine.animations[0].transforms[0] = {{0, {}, {}}};
   deleteBone(project, leader);
   check(
      project.spine.rig.transformConstraints.empty() && project.spine.animations[0].transforms.empty(),
      "deleting the copied bone removes the constraint and its keys"
   );
}

void testMixKeys(const Check& check)
{
   const Rig rig = followingRig({});
   Animation fade;
   Pose loose = setupPose(rig);
   loose.transforms[0].rotate = 0;
   keyPose(rig, fade, 6, loose, KeyScope::ChangedOnly);
   check(fade.transforms.contains(0) && near(samplePose(rig, fade, 6).transforms[0].rotate, 0), "posing keys the constraint's mixes");
   keyPose(rig, fade, 0, setupPose(rig), KeyScope::ChangedOnly);
   check(near(samplePose(rig, fade, 3).transforms[0].rotate, 0.5), "mix keys blend between frames");
}

void testSpineFiles(const Check& check)
{
   const std::string json = R"({"skeleton": {"spine": "4.1.00"}, "bones": [
      {"name": "root"}, {"name": "follower", "parent": "root"}, {"name": "leader", "parent": "root", "x": 100}
   ],
   "transform": [{"name": "follow", "order": 0, "bones": ["follower"], "target": "leader", "local": true, "relative": true,
      "rotation": 15, "x": 3, "y": 4, "scaleX": 0.5, "scaleY": -0.25, "shearY": 5, "mixRotate": 0.8, "mixX": 0.6,
      "mixScaleX": 0.4, "mixShearY": 0.2, "custom": "kept"}],
   "animations": {"walk": {"transform": {"follow": [
      {"mixRotate": 0, "mixX": 0.5, "curve": [0.1, 0, 0.2, 1, 0.1, 0.5, 0.2, 0.5, 0.1, 1, 0.2, 1, 0.1, 1, 0.2, 1, 0.1, 1, 0.2, 1, 0.1, 1, 0.2, 1]},
      {"time": 0.5, "mixRotate": 1}
   ]}}}})";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("transform.json", json), {});
   const bool loads = loaded.ok && (loaded.document.rig.transformConstraints.size() == 1);
   check(loads, "a Spine file with a transform constraint loads it");
   if (!loads)
   {
      return;
   }
   const TransformConstraintData& data = loaded.document.rig.transformConstraints[0];
   check(
      data.isLocal && data.isRelative && near(data.offsetRotation, 15) && near(data.offset, {3, 4}) &&
         near(data.offsetScale, {0.5, -0.25}) && near(data.offsetShearY, 5),
      "its modes and offsets load"
   );
   check(
      near(data.setup.rotate, 0.8) && near(data.setup.x, 0.6) && near(data.setup.y, 0.6) && near(data.setup.scaleX, 0.4) &&
         near(data.setup.scaleY, 0.4) && near(data.setup.shearY, 0.2),
      "its mixes load, y taking x where it is missing, as in Spine"
   );
   const Keys<TransformMix>& keys = loaded.document.animations.at(0).transforms.at(0);
   check(
      (keys.size() == 2) && near(keys[0].value.rotate, 0) && near(keys[0].value.y, 0.5) && near(keys[1].value.x, 1),
      "its mix keys load, absent mixes as 1"
   );

   const OrderedJson saved = toSpineJson(loaded.document);
   check(
      (saved["transform"][0]["custom"] == "kept") && !saved["transform"][0].contains("mixY"),
      "saving keeps unknown fields and leaves out mixes Spine assumes"
   );
   const SpineLoadResult again = loadSpineJson(writeTemporary("transform_saved.json", saved.dump()), {});
   check(
      again.ok && (again.document.rig.transformConstraints == loaded.document.rig.transformConstraints) &&
         (again.document.animations.at(0).transforms.at(0).size() == 2),
      "transform constraints and their keys survive a save"
   );
}

const TransformConstraintData& constraintNamed(const Rig& rig, const std::string& name)
{
   return rig.transformConstraints.at(static_cast<size_t>(rig.findTransformConstraint(name)));
}

// Spine 4.3 keeps all constraints in one list and lets any property drive any other.
void testSpine43Files(const Check& check)
{
   const std::filesystem::path file = std::filesystem::path(TEST_DATA_FOLDER) / "spine_4_3" / "spine" / "spine_4_3.json";
   const SpineLoadResult loaded = loadSpineJson(file, {});
   check(
      loaded.ok && (loaded.document.rig.transformConstraints.size() == 3) && (loaded.document.rig.ikConstraints.size() == 2),
      "a Spine 4.3 file loads the constraints of its one list"
   );
   if (!loaded.ok || (loaded.document.rig.transformConstraints.size() != 3) || (loaded.document.rig.ikConstraints.size() != 2))
   {
      return;
   }
   const Rig& rig = loaded.document.rig;
   check(
      (rig.ikConstraints[0].width == WidthMode::Volume) && (rig.ikConstraints[1].width == WidthMode::Uniform),
      "what stretching does to the width loads"
   );
   check(constraintNamed(rig, "gears").mappings.size() == 2, "one property can drive two others");
   const TransformConstraintData& follow = constraintNamed(rig, "follow");
   check(
      follow.mappings.empty() && near(follow.setup.rotate, 0.5) && near(follow.setup.x, 1) && near(follow.setup.y, 0),
      "a plain copy loads as one, and what it does not list is not copied"
   );

   Rig turned = rig;
   turned.bones[static_cast<size_t>(rig.findBone("dial"))].rotation = 30;
   const double lifted = solved(turned).origin(rig.findBone("lift")).y;
   turned.bones[static_cast<size_t>(rig.findBone("dial"))].rotation = 170;
   const double limited = solved(turned).origin(rig.findBone("lift")).y;
   check(near(lifted, 60) && near(limited, 90), "turning one bone lifts another, up to its limit");

   const Keys<DrawOrder>& order = loaded.document.animations.back().drawOrder;
   check(
      (order.size() == 3) && (order[0].value == DrawOrder{0, 2, 3, 1}) && (order[1].value == DrawOrder{2, 3, 1, 0}),
      "the order of a folder's parts joins the order of all parts"
   );

   const OrderedJson saved = toSpineJson(loaded.document);
   check(
      saved.contains("constraints") && !saved.contains("ik") && !saved.contains("transform") && (saved["constraints"].size() == 7) &&
         (saved["constraints"][0]["name"] == "gears") && (saved["constraints"][4]["scaleY"] == "uniform"),
      "a 4.3 file is saved as one, in the order the constraints run"
   );
   const SpineLoadResult again = loadSpineJson(writeTemporary("saved_4_3.json", saved.dump()), {});
   check(again.ok && (again.document.rig == rig), "the character survives a save as Spine 4.3");

   const auto project = Project::open(writeTemporary("for_4_3.json", saved.dump()));
   check(project && (project->settings.exports.spineVersion == "4.3"), "a character from Spine 4.3 exports for 4.3 games");

   const SliderConstraintData& bloom = rig.sliders.at(0);
   check(
      bloom.isDrivenByBone() && bloom.isLooped && bloom.isAdditive && near(bloom.to, 3, 1e-4) && !rig.sliders.at(1).isDrivenByBone(),
      "sliders load, with their times in frames"
   );
   Rig opened = rig;
   opened.bones[static_cast<size_t>(rig.findBone("dial"))].rotation = 20;
   const int petal = rig.findBone("petal");
   const auto petalScale = [&](const Rig& shown)
   { return lengthOf(solved(shown).bones[static_cast<size_t>(petal)].applyToDirection({1, 0})); };
   check(petalScale(opened) > petalScale(rig), "turning the bone that drives a slider moves the slider's animation on");

   std::string error;
   check(
      !saveSpineSkeleton(loaded.document, emptyTestFolder("skel_4_3") / "a.skel", error) && (error.find("4.3") != std::string::npos),
      "a 4.2 binary skeleton that would lose a 4.3 feature is refused with the reason"
   );

   OrderedJson older = saved;
   toConstraintLists(older);
   const std::vector<std::string> notes = withoutNewerFeatures(older);
   check(
      (notes.size() == 5) && (older["transform"].size() == 1) && !older["animations"]["turn"]["transform"].contains("gears"),
      "an export for an older Spine says what it leaves out"
   );
}
}  // namespace

void testTransformConstraints(const Check& check)
{
   testSpine43Files(check);
   testWorldMode(check);
   testLocalMode(check);
   testKeepInPlace(check);
   testMixKeys(check);
   testSpineFiles(check);
}
