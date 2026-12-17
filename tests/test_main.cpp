// Unit tests for the core: IK, curves, Spine round trip, pixel shrink, cycle tools, exports.
// Optional argument: a project file; then the rig's IK is checked against its setup pose.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "core/cycle_tools.h"
#include "core/pose.h"
#include "core/project.h"
#include "exporters/engine_spriteset.h"
#include "exporters/frame_strip.h"
#include "io/spine_json.h"
#include "pixel/shrinker.h"

namespace
{
int failures = 0;
int checks = 0;

void check(bool condition, const std::string& what)
{
   ++checks;
   if (!condition)
   {
      ++failures;
      std::printf("FAILED: %s\n", what.c_str());
   }
}

bool near(double a, double b, double tolerance = 1e-3)
{
   return std::abs(a - b) <= tolerance;
}

// A leg: hip -> thigh -> shin, with an IK target at the ankle and a bent knee.
Rig makeLegRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"thigh_front", 0, {0, 100}, -100, {1, 1}, 50, ""});
   rig.bones.push_back({"shin_front", 1, {50, 0}, 30, {1, 1}, 50, ""});
   rig.bones.push_back({"thigh_back", 0, {10, 100}, -80, {1, 1}, 50, ""});
   rig.bones.push_back({"shin_back", 3, {50, 0}, -30, {1, 1}, 50, ""});
   rig.bones.push_back({"ik_foot_front", 0, {}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"ik_foot_back", 0, {}, 0, {1, 1}, 0, ""});
   const WorldPose world = solveWorld(rig, setupPose(rig));
   rig.bones[5].position = world.tip(2, 50);
   rig.bones[6].position = world.tip(4, 50);
   rig.ikConstraints.push_back({"leg_front_ik", {1, 2}, 5, true, 1});
   rig.ikConstraints.push_back({"leg_back_ik", {3, 4}, 6, false, 1});
   return rig;
}

// Bend sides must follow Spine: the IK must give back the setup pose it was built from.
bool ikKeepsSetupPose(const Rig& rig, double tolerance = 0.05)
{
   const Pose pose = setupPose(rig);
   const WorldPose ik = solveWorld(rig, pose);
   Rig withoutIk = rig;
   withoutIk.ikConstraints.clear();
   Pose plain = pose;
   plain.ik.clear();
   const WorldPose fk = solveWorld(withoutIk, plain);
   bool same = true;
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const Vec2 a = ik.tip(static_cast<int>(i), rig.bones[i].length);
      const Vec2 b = fk.tip(static_cast<int>(i), rig.bones[i].length);
      if (!near(a.x, b.x, tolerance) || !near(a.y, b.y, tolerance))
      {
         std::printf("  bone %s: IK (%.2f, %.2f) vs setup (%.2f, %.2f)\n", rig.bones[i].name.c_str(), a.x, a.y, b.x, b.y);
         same = false;
      }
   }
   return same;
}

void testIk()
{
   Rig rig = makeLegRig();
   check(ikKeepsSetupPose(rig), "two-bone IK reproduces the setup pose (both bend directions)");

   Pose pose = setupPose(rig);
   pose.bones[5].position = pose.bones[5].position + Vec2{15, 10};
   const WorldPose world = solveWorld(rig, pose);
   const Vec2 tip = world.tip(2, 50);
   check(
      near(tip.x, pose.bones[5].position.x, 0.01) && near(tip.y, pose.bones[5].position.y, 0.01), "the foot follows a reachable IK target"
   );

   Pose far = setupPose(rig);
   far.bones[5].position = {500, 500};
   const WorldPose stretched = solveWorld(rig, far);
   check(near(lengthOf(stretched.tip(2, 50) - stretched.origin(2)), 50, 0.01), "an unreachable target keeps bone lengths");
}

// A boot under a squashed shin keeps its size and follows the shin's end and rotation.
void testNoScale()
{
   Rig rig;
   rig.bones.push_back({"shin", -1, {0, 0}, -90, {0.5, 1}, 100, ""});
   rig.bones.push_back({"boot", 0, {100, 0}, 90, {1, 1}, 40, ""});
   rig.bones[1].transform = TransformMode::NoScale;
   const WorldPose world = solveWorld(rig, setupPose(rig));
   const Vec2 ankle = world.origin(1);
   const Vec2 toe = world.tip(1, 40);
   check(near(ankle.x, 0, 0.01) && near(ankle.y, -50, 0.01), "a no-scale bone sits at the end of its squashed parent");
   check(near(toe.x - ankle.x, 40, 0.01) && near(toe.y - ankle.y, 0, 0.01), "a no-scale bone keeps its length and turns with its parent");
}

void testPoseTool()
{
   Rig rig = makeLegRig();
   rig.ikConstraints.clear();
   Pose pose = setupPose(rig);
   pose.ik.clear();
   const Vec2 target{30, 20};
   reachWithChain(rig, pose, 2, 2, target);
   const Vec2 tip = solveWorld(rig, pose).tip(2, 50);
   check(near(tip.x, target.x, 0.05) && near(tip.y, target.y, 0.05), "the pose tool drags a chain tip onto the cursor");
}

void testCurves()
{
   const Curve linear;
   check(near(linear.progressAt(0.25), 0.25), "linear easing");
   const Curve stepped{CurveType::Stepped, {}};
   check(near(stepped.progressAt(0.9), 0.0), "stepped holds the value");
   const Curve easeInOut{CurveType::Bezier, {0.42, 0.0, 0.58, 1.0}};
   check(near(easeInOut.progressAt(0.5), 0.5, 1e-3) && (easeInOut.progressAt(0.1) < 0.1), "ease in-out is slow at the start and symmetric");

   Keys<double> keys;
   setKey(keys, 0, 0.0);
   setKey(keys, 10, 100.0);
   check(near(*sampleKeys(keys, 5.0), 50.0), "sampling between keys");
   check(near(*sampleKeys(keys, 20.0), 100.0), "the last key holds");
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = std::filesystem::temp_directory_path() / "kinetik_tests" / name;
   std::filesystem::create_directories(path.parent_path());
   std::ofstream(path) << text;
   return path;
}

void testSpineRoundTrip()
{
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00", "images": "./parts/"},
      "bones": [
         {"name": "root"},
         {"name": "arm", "parent": "root", "x": 10, "y": 20, "rotation": 45, "length": 30},
         {"name": "hand", "parent": "arm", "x": 30, "length": 10},
         {"name": "target", "parent": "root", "x": 40, "y": 30}
      ],
      "slots": [{"name": "arm", "bone": "arm", "attachment": "arm"}],
      "ik": [{"name": "arm_ik", "bones": ["arm", "hand"], "target": "target", "bendPositive": false}],
      "skins": [{"name": "default", "attachments": {"arm": {"arm": {"x": 15, "rotation": -90, "width": 20, "height": 40},
                                                          "arm_bent": {"x": 15, "width": 20, "height": 40}}}}],
      "animations": {"wave": {
         "bones": {"arm": {"rotate": [{"value": 0, "curve": [0.1, 0, 0.2, 10]}, {"time": 0.3, "value": 10}],
                           "shear": [{"x": 5}]}},
         "slots": {"arm": {"attachment": [{"name": "arm"}, {"time": 0.2, "name": "arm_bent"}], "rgba": [{"color": "ffffffff"}]}},
         "ik": {"arm_ik": [{"mix": 1, "bendPositive": false}, {"time": 0.3, "mix": 0.5}]},
         "events": [{"time": 0.1, "name": "step"}]
      }}
   })";
   const auto path = writeTemporary("roundtrip.json", json);
   const SpineLoadResult loaded = loadSpineJson(path, {});
   check(loaded.ok, "a Spine 4.1 skeleton loads");
   if (!loaded.ok)
   {
      return;
   }
   check(near(loaded.document.skeletonFps, 30), "the frame rate is inferred from the key times");
   const Animation& wave = loaded.document.animations.at(0);
   const auto& rotate = wave.bones.at(1).rotate;
   check((rotate.size() == 2) && (rotate[1].frame == 9), "key times become frames");
   check(
      (rotate[0].curve.type == CurveType::Bezier) && near(rotate[0].curve.handles[0], 1.0 / 3.0) && near(rotate[0].curve.handles[3], 1.0),
      "absolute bezier handles become normalized"
   );
   check(wave.attachments.at(0).size() == 2, "attachment keys load");

   const auto again = writeTemporary("roundtrip_saved.json", toSpineJson(loaded.document).dump());
   const SpineLoadResult reloaded = loadSpineJson(again, {});
   check(reloaded.ok && (reloaded.document.animations.at(0).bones.at(1).rotate[0].curve == rotate[0].curve), "curves survive a save");
   const auto saved = toSpineJson(loaded.document);
   check(saved["animations"]["wave"]["bones"]["arm"].contains("shear"), "unknown bone timelines survive a save");
   check(saved["animations"]["wave"]["slots"]["arm"].contains("rgba"), "unknown slot timelines survive a save");
   check(saved["animations"]["wave"].contains("events"), "events survive a save");
}

void testShrink()
{
   constexpr int scale = 4;
   const Rgba black{0, 0, 0, 255};
   const Rgba red{200, 40, 40, 255};
   const Rgba arc{22, 18, 24, 255};
   const Palette palette({black, red, arc}, 2, 0);
   Image render(5 * scale, 5 * scale);
   for (int y = scale; y < 4 * scale; ++y)
   {
      for (int x = scale; x < 4 * scale; ++x)
      {
         render.at(x, y) = red;
      }
   }
   // A line through the middle block, and joint-arc pixels that must be ignored.
   for (int x = 2 * scale; x < 3 * scale; ++x)
   {
      render.at(x, 2 * scale) = black;
      render.at(x, 2 * scale + 1) = arc;
   }
   ShrinkSettings settings;
   settings.scale = scale;
   const Image sprite = shrinkToSprite(render, palette, settings);
   check((sprite.width == 5) && (sprite.height == 5), "one sprite pixel per block");
   check(sprite.at(1, 1) == black, "the silhouette gets a fresh outline");
   check(sprite.at(2, 2) == black, "a line inside the figure is kept");
   check(sprite.at(0, 0).a == 0, "empty blocks stay transparent");

   settings.innerLineShare = 1.0;
   const Image noInner = shrinkToSprite(render, palette, settings);
   check(noInner.at(2, 2) == red, "joint-arc colours never win a pixel");
}

void testCycleTools()
{
   const Rig rig = makeLegRig();
   Animation walk = newCycle("walk", 8, 80);
   Pose contact = setupPose(rig);
   contact.bones[5].position = contact.bones[5].position + Vec2{20, 0};
   contact.bones[6].position = contact.bones[6].position + Vec2{-20, 0};
   keyPose(rig, walk, 0, contact, KeyScope::Everything);
   mirrorFirstHalf(rig, walk);
   const Pose half = samplePose(rig, walk, 4);
   check(near(half.bones[5].position.x - rig.bones[5].position.x, -20), "mirroring swaps the front foot's offset");
   check(near(half.bones[6].position.x - rig.bones[6].position.x, 20), "mirroring swaps the back foot's offset");
   const Pose end = samplePose(rig, walk, 8);
   check(near(end.bones[5].position.x, contact.bones[5].position.x), "the loop is closed on the first pose");

   insertFrames(walk, 2, 2);
   check((walk.frameCount == 10) && walk.hasKeyAt(6) && !walk.hasKeyAt(4), "inserting frames shifts later keys");
   deleteFrames(walk, 2, 2);
   check((walk.frameCount == 8) && walk.hasKeyAt(4), "deleting frames shifts them back");
   check(counterpartName("upperarm_front") == "upperarm_back", "front pairs with back");
   check(counterpartName("torso") == "torso", "unpaired bones stay");
}

void testEngineExport()
{
   SheetRow row;
   row.name = "player_test_r";
   row.frames = {Image(72, 48), Image(72, 48)};
   row.durationsMs = {80, 160};
   SheetRow left = row;
   left.name = "player_test_l";
   left.cell.origin.x = 36;
   const std::vector<SheetRow> rows{row, left};
   const PackedSheet sheet = packRows(rows);
   const auto json = engineAnimationsJson(rows, sheet, "data/sprites/test.png");
   check((sheet.image.width == 144) && (sheet.image.height == 96), "rows stack in the sheet");
   check(json["player_test_l"]["frame_offset"][1] == 48, "the second row's offset");
   check(json["player_test_r"]["frame_durations"][1] == 160, "per-frame durations");
   check(json["player_test_r"]["sprite_count"] == 2, "sprite count");
}

void testProject(const std::filesystem::path& path)
{
   const auto project = Project::open(path);
   check(project.has_value(), "the project opens: " + path.string());
   if (!project)
   {
      std::printf("  %s\n", project.error().c_str());
      return;
   }
   // Files store positions rounded to 0.01 of a large-art pixel.
   constexpr double fileRounding = 0.25;
   check(ikKeepsSetupPose(project->spine.rig, fileRounding), "the project's IK keeps its setup pose (bend directions match the rig)");
   check(!project->palette.isEmpty(), "the project has a palette");
}
}  // namespace

int main(int argc, char** argv)
{
   testIk();
   testNoScale();
   testPoseTool();
   testCurves();
   testSpineRoundTrip();
   testShrink();
   testCycleTools();
   testEngineExport();
   for (int i = 1; i < argc; ++i)
   {
      if (std::filesystem::is_regular_file(argv[i]))
      {
         testProject(argv[i]);
      }
   }
   std::printf("%d checks, %d failed\n", checks, failures);
   return (failures == 0) ? 0 : 1;
}
