// Unit tests for the core: IK, curves, Spine round trip, pixel shrink, cycle tools, exports.
// Optional argument: a project file; then the rig's IK is checked against its setup pose.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "check.h"
#include "core/animation_mixer.h"
#include "core/curves.h"
#include "core/cycle_tools.h"
#include "core/image.h"
#include "core/key_edits.h"
#include "core/layer_import.h"
#include "core/physics.h"
#include "core/pose.h"
#include "core/project.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "core/skins.h"
#include "core/stale_frames.h"
#include "exporters/engine_spriteset.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/frame_strip.h"
#include "io/examples.h"
#include "io/layered_file.h"
#include "io/mix_setup_json.h"
#include "io/program_pipe.h"
#include "io/spine_json.h"
#include "io/zip_archive.h"
#include "layered_fixtures.h"
#include "motion_tests.h"
#include "pixel/frame_renderer.h"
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
   rig.ikConstraints.push_back({.name = "leg_front_ik", .bones = {1, 2}, .target = 5, .setup = {.bendPositive = true}});
   rig.ikConstraints.push_back({.name = "leg_back_ik", .bones = {3, 4}, .target = 6, .setup = {.bendPositive = false}});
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

// A leg squashed along its length, as the ninja's idle does it: the thigh at 0.8 of its length, the
// shin inheriting no scale. Games picture the shin squashed like the thigh, so a target the real
// shin could reach is out of reach for them and they keep the leg straight. Kinetik shows that.
void testIkUnderSquashedThigh()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"thigh", 0, {0, 100}, -90, {0.8, 1}, 50, ""});
   rig.bones.push_back({.name = "shin", .parent = 1, .position = {50, 0}, .rotation = 30, .length = 50, .transform = TransformMode::NoScale}
   );
   rig.bones.push_back({"target", 0, {20, 17}, 0, {1, 1}, 0, ""});  // 85 px from the hip; the squashed leg reaches 80
   rig.ikConstraints.push_back({.name = "leg_ik", .bones = {1, 2}, .target = 3, .setup = {.bendPositive = true}});
   const WorldPose world = solveWorld(rig, setupPose(rig));

   const Vec2 hip = world.origin(1);
   const double toTarget = directionDegrees(Vec2{20, 17} - hip);
   const double thigh = directionDegrees(world.bones[1].applyToDirection({1, 0}));
   const double shin = directionDegrees(world.bones[2].applyToDirection({1, 0}));
   check(near(thigh, toTarget, 0.01) && near(shin, toTarget, 0.01), "a squashed leg stays straight towards a target games cannot reach");

   Pose close = setupPose(rig);
   close.bones[3].position = {20, 60};  // 45 px from the hip: within reach of the squashed leg too
   const WorldPose bent = solveWorld(rig, close);
   const double thighTurn = directionDegrees(bent.bones[1].applyToDirection({1, 0}));
   const double shinTurn = directionDegrees(bent.bones[2].applyToDirection({1, 0}));
   check(std::abs(wrapDegrees(shinTurn - thighTurn)) > 10, "a squashed leg bends for a target within its squashed reach");
}

// A leg below a hip that squashes it along its length (the ninja's idle): the runtimes solve the
// IK in the hip's own space, where the leg is not squashed, so the foot still lands on its target.
void testIkBelowSquashingHip()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"hip", 0, {0, 100}, -90, {0.6, 1}, 0, ""});
   rig.bones.push_back({"thigh", 1, {0, 0}, 0, {1, 1}, 50, ""});
   rig.bones.push_back({"shin", 2, {50, 0}, 30, {1, 1}, 50, ""});
   rig.bones.push_back({"target", 0, {15, 50}, 0, {1, 1}, 0, ""});
   rig.ikConstraints.push_back({.name = "leg_ik", .bones = {2, 3}, .target = 4, .setup = {.bendPositive = true}});
   const WorldPose world = solveWorld(rig, setupPose(rig));
   const Vec2 foot = world.tip(3, 50);
   check(near(foot.x, 15, 0.01) && near(foot.y, 50, 0.01), "a leg below a squashing hip still puts the foot on its target");
}

// The pictures of an animation's frames are redrawn only where a changed key changes the pose.
void testStaleFrames()
{
   const Rig rig = makeLegRig();
   const BoneData& hip = rig.bones[1];
   Animation animation;
   animation.frameCount = 10;
   for (const int frame : {0, 4, 9})
   {
      keyBone(rig, animation, frame, 1, {hip.position, hip.rotation + frame, hip.scale});
   }
   const std::vector<Pose> drawn = framePoses(rig, animation);
   const std::vector<std::optional<Pose>> pictures(drawn.begin(), drawn.end());
   check(staleFrames(pictures, drawn).empty(), "no frame needs a new picture while nothing changed");
   check(staleFrames({}, drawn).size() == drawn.size(), "every frame without a picture needs one");

   keyBone(rig, animation, 9, 1, {hip.position, hip.rotation + 90, hip.scale});
   check(
      staleFrames(pictures, framePoses(rig, animation)) == std::vector<int>{5, 6, 7, 8, 9},
      "a changed key makes only the frames between it and the key before it need new pictures"
   );
}

// Which side of the hip-to-foot line the knee is on (positive: left, seen along the line).
double kneeSide(const WorldPose& world)
{
   const Vec2 hip = world.origin(1);
   const Vec2 knee = world.origin(2);
   const Vec2 foot = world.tip(2, 50);
   const Vec2 reach = foot - hip;
   const Vec2 toKnee = knee - hip;
   return (reach.x * toKnee.y) - (reach.y * toKnee.x);
}

void testIkOptions()
{
   const Rig rig = makeLegRig();
   Pose pose = setupPose(rig);
   pose.bones[5].position = pose.bones[5].position + Vec2{10, 15};
   const WorldPose bent = solveWorld(rig, pose);
   pose.ik[0].bendPositive = !pose.ik[0].bendPositive;
   const WorldPose flipped = solveWorld(rig, pose);
   const Vec2 target = pose.bones[5].position;
   check(kneeSide(bent) * kneeSide(flipped) < 0, "flipping the bend puts the knee on the other side");
   check(near(lengthOf(flipped.tip(2, 50) - target), 0, 0.01), "a flipped knee still puts the foot on its target");

   Pose far = setupPose(rig);
   far.bones[5].position = {0, 0};
   far.bones[1].position = {0, 160};  // hip 160 px above the target, legs only 100 long
   far.ik[0].stretch = true;
   const WorldPose stretched = solveWorld(rig, far);
   check(near(lengthOf(stretched.tip(2, 50)), 0, 0.01), "stretch lets a leg reach a target out of reach");
   check(near(bakeIk(rig, far).bones[1].scale.y, 1), "stretch keeps the width unless uniform");
   Rig uniformRig = rig;
   uniformRig.ikConstraints[0].width = WidthMode::Uniform;
   check(near(bakeIk(uniformRig, far).bones[1].scale.y, 1.6, 0.01), "uniform stretch scales the width too");

   Pose straight = setupPose(rig);
   straight.bones[1].position = {0, 100};
   straight.bones[5].position = {0, 0};  // exactly at full reach
   const double hard = lengthOf(solveWorld(rig, straight).tip(2, 50) - Vec2{0, 100});
   straight.ik[0].softness = 10;
   const double soft = lengthOf(solveWorld(rig, straight).tip(2, 50) - Vec2{0, 100});
   check(near(hard, 100, 0.01) && (soft < 99), "softness eases the leg out before it locks straight");

   Rig arm;
   arm.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   arm.bones.push_back({"arm", 0, {0, 0}, 0, {1, 1}, 40, ""});
   arm.bones.push_back({"aim", 0, {20, 20}, 0, {1, 1}, 0, ""});
   arm.ikConstraints.push_back({.name = "aim_ik", .bones = {1}, .target = 2, .setup = {.compress = true}});
   const WorldPose aimed = solveWorld(arm, setupPose(arm));
   check(near(lengthOf(aimed.tip(1, 40) - Vec2{20, 20}), 0, 0.01), "compress shrinks a single bone onto a closer target");

   Keys<IkValue> keys;
   setKey(keys, 0, IkValue{.softness = 0, .bendPositive = true});
   setKey(keys, 10, IkValue{.softness = 20, .bendPositive = false, .stretch = true});
   const IkValue middle = *sampleKeys(keys, 5);
   check(near(middle.softness, 10) && middle.bendPositive && !middle.stretch, "softness blends, bend and stretch hold until the next key");

   Animation walk;
   const Pose before = samplePose(rig, walk, 0);
   Pose changed = before;
   changed.ik[1].bendPositive = !changed.ik[1].bendPositive;
   keyPose(rig, walk, 3, changed, KeyScope::ChangedOnly);
   check(
      walk.ik.contains(1) && (samplePose(rig, walk, 3).ik[1].bendPositive == changed.ik[1].bendPositive) && !walk.ik.contains(0),
      "keying a flipped bend keys that limb only"
   );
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

// The Spine runtimes' bezier: forward differencing to nine points, then straight lines between
// them (CurveTimeline.setBezier and getBezierValue), written out for one segment from (0, 0)
// to (1, 1).
double spineRuntimeBezier(const std::array<double, 4>& h, double time)
{
   const double tmpx = (-h[0] * 2 + h[2]) * 0.03;
   const double tmpy = (-h[1] * 2 + h[3]) * 0.03;
   const double dddx = ((h[0] - h[2]) * 3 + 1) * 0.006;
   const double dddy = ((h[1] - h[3]) * 3 + 1) * 0.006;
   double ddx = tmpx * 2 + dddx;
   double ddy = tmpy * 2 + dddy;
   double dx = h[0] * 0.3 + tmpx + dddx * 0.16666667;
   double dy = h[1] * 0.3 + tmpy + dddy * 0.16666667;
   std::vector<double> xs{0};
   std::vector<double> ys{0};
   double x = dx;
   double y = dy;
   for (int i = 0; i < 9; ++i)
   {
      xs.push_back(x);
      ys.push_back(y);
      dx += ddx;
      dy += ddy;
      ddx += dddx;
      ddy += dddy;
      x += dx;
      y += dy;
   }
   xs.push_back(1);
   ys.push_back(1);
   for (size_t i = 1; i < xs.size(); ++i)
   {
      if (xs[i] >= time)
      {
         return ys[i - 1] + (time - xs[i - 1]) / (xs[i] - xs[i - 1]) * (ys[i] - ys[i - 1]);
      }
   }
   return 1;
}

void testSpineBezierEvaluation()
{
   for (const EasingPreset& preset : easingPresets())
   {
      if (preset.curve.type != CurveType::Bezier)
      {
         continue;
      }
      bool matches = true;
      for (double t = 0; t <= 1.0; t += 0.05)
      {
         matches = matches && near(preset.curve.progressAt(t), spineRuntimeBezier(preset.curve.handles, t), 1e-6);
      }
      check(matches, std::string("\"") + preset.label + "\" eases like the Spine runtimes");
   }
}

void testCurveGraph()
{
   BoneTimelines timelines;
   setKey(timelines.rotate, 0, 0.0);
   setKey(timelines.rotate, 10, 90.0);
   setKey(timelines.translate, 0, Vec2{0, 0});
   setKey(timelines.translate, 8, Vec2{16, -8});
   check(
      keyedChannels(timelines) == std::vector<CurveChannel>{CurveChannel::Rotate, CurveChannel::TranslateX, CurveChannel::TranslateY},
      "the graph lists the keyed channels"
   );
   check(near(channelValueAt(timelines, CurveChannel::TranslateY, 4), -4), "a channel reads its own value");
   check(near(channelValueAt(timelines, CurveChannel::ScaleX, 4), 1), "an unkeyed scale stays at one");
   dragHandle(timelines, CurveChannel::Rotate, 1, Handle::Out, {12, 50});
   check(timelines.rotate[1].curve == Curve{}, "the last key starts no segment");

   const Curve& curve = timelines.rotate[0].curve;
   dragHandle(timelines, CurveChannel::Rotate, 0, Handle::Out, {5, 0});
   check(
      (curve.type == CurveType::Bezier) && (channelValueAt(timelines, CurveChannel::Rotate, 2) < 18), "dragging the out handle eases in"
   );
   dragHandle(timelines, CurveChannel::Rotate, 0, Handle::In, {15, 90});
   check(near(curve.handles[2], 1.0), "a handle stays within its segment in time");
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 10), 90), "shaping keeps the key values");
}

void testCurveBumps()
{
   BoneTimelines timelines;
   setKey(timelines.rotate, 0, 0.0);
   setKey(timelines.rotate, 10, 0.0);
   dragHandle(timelines, CurveChannel::Rotate, 0, Handle::Out, {3, 20});
   dragHandle(timelines, CurveChannel::Rotate, 0, Handle::In, {7, 20});
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 5), 15, 0.5), "handles raise a bump between two equal keys");
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 10), 0), "a bump keeps the key values");

   const Curve straight;
   bendSegment(timelines, CurveChannel::Rotate, 0, straight, 0.5, 12);
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 5), 12, 0.2), "pulling a flat curve makes a bump under the mouse");
   bendSegment(timelines, CurveChannel::Rotate, 0, straight, 0.5, 0);
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 5), 0), "bending starts from the curve as it was");

   setKey(timelines.rotate, 10, 30.0);
   bendSegment(timelines, CurveChannel::Rotate, 0, straight, 0.5, 6);
   check(near(channelValueAt(timelines, CurveChannel::Rotate, 5), 21, 0.3), "pulling a moving curve bends it the same way");

   // A bezier is linear in its heights: Spine's absolute handles give the bump plus the easing.
   const Curve bump{CurveType::Bezier, {0.2, 0.2, 0.7, 0.7}, {5, -3}};
   bool matches = true;
   for (double t = 0; t <= 1.0; t += 0.05)
   {
      const double spine = spineRuntimeBezier({0.2, 5, 0.7, -3}, t) - spineRuntimeBezier({0.2, 0, 0.7, 0}, t);
      matches = matches && near(bump.valueAt(t, 0, 0), spine, 1e-6);
   }
   check(matches, "a bump plays like the Spine runtimes");
}

void testSeparateAxes()
{
   BoneTimelines timelines;
   setKey(timelines.translate, 0, Vec2{0, 0});
   setKey(timelines.translate, 10, Vec2{10, 10});
   check(areAxesLinked(timelines, CurveChannel::TranslateY), "move keys start with x and y linked");
   dragHandle(timelines, CurveChannel::TranslateY, 0, Handle::Out, {5, 0});
   check(channelValueAt(timelines, CurveChannel::TranslateX, 2) < 1.8, "linked, shaping y shapes x too");

   setAxesLinked(timelines, CurveChannel::TranslateY, false);
   setSegmentEasing(timelines, CurveChannel::TranslateX, 0, Curve{});
   check(
      near(channelValueAt(timelines, CurveChannel::TranslateX, 2), 2) && (channelValueAt(timelines, CurveChannel::TranslateY, 2) < 1.8),
      "unlinked, x and y ease on their own"
   );
   setSegmentEasing(timelines, CurveChannel::TranslateY, 0, Curve{CurveType::Stepped});
   check(
      areAxesLinked(timelines, CurveChannel::TranslateY) && near(channelValueAt(timelines, CurveChannel::TranslateX, 5), 0),
      "holding a key holds x and y"
   );

   BoneTimelines walk;
   setKey(walk.translate, 0, Vec2{0, 0});
   setKey(walk.translate, 10, Vec2{10, 0});
   dragHandle(walk, CurveChannel::TranslateY, 0, Handle::Out, {3, 4});
   check(
      !areAxesLinked(walk, CurveChannel::TranslateY) && (channelValueAt(walk, CurveChannel::TranslateY, 5) > 0.5) &&
         near(channelValueAt(walk, CurveChannel::TranslateX, 5), 5),
      "a bump on y unlinks it, so x keeps its easing"
   );
   setAxesLinked(walk, CurveChannel::TranslateY, true);
   check(near(channelValueAt(walk, CurveChannel::TranslateY, 5), 0), "linking again drops y's own shape");
}

void testShearCurves()
{
   BoneTimelines lean;
   setKey(lean.shear, 0, Vec2{0, 0});
   setKey(lean.shear, 10, Vec2{20, -10});
   check(keyedChannels(lean) == std::vector<CurveChannel>{CurveChannel::ShearX, CurveChannel::ShearY}, "the graph lists shear keys");
   check(near(channelValueAt(lean, CurveChannel::ShearY, 5), -5), "a shear channel reads its own value");
   setAxesLinked(lean, CurveChannel::ShearY, false);
   dragHandle(lean, CurveChannel::ShearY, 0, Handle::Out, {5, 0});
   check(
      near(sampleKeys(lean.shear, 2.0)->x, 4) && (sampleKeys(lean.shear, 2.0)->y > -1.8),
      "shaping a shear curve changes how the animation plays it"
   );
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = testTempRoot() / name;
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

   SpineDocument shaped = loaded.document;
   BoneTimelines& shapedArm = shaped.animations.at(0).bones.at(1);
   const Curve& curve = shapedArm.rotate[0].curve;
   dragHandle(shapedArm, CurveChannel::Rotate, 0, Handle::Out, {2.25, 14});
   dragHandle(shapedArm, CurveChannel::Rotate, 0, Handle::In, {5.4, 11});
   const auto shapedPath = writeTemporary("roundtrip_shaped.json", toSpineJson(shaped).dump());
   const SpineLoadResult shapedAgain = loadSpineJson(shapedPath, {});
   const Curve& read = shapedAgain.document.animations.at(0).bones.at(1).rotate[0].curve;
   bool same = (read.type == CurveType::Bezier);
   for (size_t i = 0; i < read.handles.size(); ++i)
   {
      same = same && near(read.handles[i], curve.handles[i], 1e-3);
   }
   check(shapedAgain.ok && same, "a shaped curve with overshoot survives a save as a Spine bezier");
   check(!saved["ik"][0].contains("mix"), "an untouched IK constraint keeps its text");
}

void testSpineAxisCurves()
{
   // Frame 0 to 3 at 30 fps; x moves 0 -> 30 easing in, y stays at 0 with a bump; the scale
   // key is written the way older Kinetik files are: y does not move and has no bump.
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00"},
      "bones": [{"name": "root"}, {"name": "hip", "parent": "root"}],
      "animations": {"hop": {"bones": {"hip": {
         "translate": [{"x": 0, "y": 0, "curve": [0.03, 0, 0.07, 30, 0.02, 8, 0.08, 8]}, {"time": 0.1, "x": 30, "y": 0}],
         "scale": [{"x": 1, "y": 1, "curve": [0.04, 1.2, 0.06, 2, 0.04, 1, 0.06, 1]}, {"time": 0.1, "x": 2, "y": 1}]
      }}}}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("axes.json", json), {});
   if (!loaded.ok)
   {
      check(false, "a skeleton with separate x and y curves loads");
      return;
   }
   const BoneTimelines& hip = loaded.document.animations.at(0).bones.at(1);
   check(!areAxesLinked(hip, CurveChannel::TranslateY), "different x and y curves load unlinked");
   check(channelValueAt(hip, CurveChannel::TranslateY, 1.5) > 4, "a bump on a still channel loads");
   check(areAxesLinked(hip, CurveChannel::ScaleY), "a still channel without a bump stays linked");

   const SpineLoadResult again = loadSpineJson(writeTemporary("axes_saved.json", toSpineJson(loaded.document).dump()), {});
   const BoneTimelines& hipAgain = again.document.animations.at(0).bones.at(1);
   bool same = again.ok;
   for (double frame = 0; same && (frame <= 3); frame += 0.25)
   {
      for (CurveChannel channel : keyedChannels(hip))
      {
         same = same && near(channelValueAt(hip, channel, frame), channelValueAt(hipAgain, channel, frame), 1e-6);
      }
   }
   check(same && !areAxesLinked(hipAgain, CurveChannel::TranslateY), "separate x and y curves and bumps survive a save");
}

void testSpineIkRoundTrip()
{
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00"},
      "bones": [
         {"name": "root"},
         {"name": "arm", "parent": "root", "length": 30},
         {"name": "hand", "parent": "arm", "x": 30, "length": 10},
         {"name": "target", "parent": "root", "x": 40, "y": 30}
      ],
      "ik": [{"name": "arm_ik", "bones": ["arm", "hand"], "target": "target", "mix": 0.8, "softness": 5, "stretch": true,
              "uniform": true}],
      "animations": {"reach": {"ik": {"arm_ik": [
         {"mix": 1, "softness": 2, "bendPositive": false, "stretch": true, "curve": [0.1, 1, 0.2, 0.5, 0.1, 2, 0.2, 8]},
         {"time": 0.3, "mix": 0.5, "softness": 8}
      ]}}}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("ik.json", json), {});
   check(loaded.ok, "a skeleton with Spine IK options loads");
   if (!loaded.ok)
   {
      return;
   }
   const IkConstraintData& ik = loaded.document.rig.ikConstraints.at(0);
   check(
      near(ik.setup.mix, 0.8) && near(ik.setup.softness, 5) && ik.setup.stretch && (ik.width == WidthMode::Uniform), "IK setup options load"
   );
   const Keys<IkValue>& keys = loaded.document.animations.at(0).ik.at(0);
   check(near(keys[0].value.softness, 2) && keys[0].value.stretch && !keys[0].value.bendPositive, "IK key options load");
   check(!keys[1].value.stretch && keys[1].value.bendPositive, "an IK key without a switch takes Spine's default");

   SpineDocument edited = loaded.document;
   edited.rig.ikConstraints[0].setup.bendPositive = false;
   edited.rig.ikConstraints[0].setup.softness = 0;
   edited.animations[0].ik[0][1].value.compress = true;
   const SpineLoadResult reloaded = loadSpineJson(writeTemporary("ik_saved.json", toSpineJson(edited).dump()), {});
   check(reloaded.ok, "the edited skeleton loads again");
   if (!reloaded.ok)
   {
      return;
   }
   const IkConstraintData& again = reloaded.document.rig.ikConstraints.at(0);
   check(
      !again.setup.bendPositive && near(again.setup.softness, 0) && again.setup.stretch && (again.width == WidthMode::Uniform),
      "IK setup edits survive a save"
   );
   const Keys<IkValue>& keysAgain = reloaded.document.animations.at(0).ik.at(0);
   check(
      (keysAgain[0].value == keys[0].value) && keysAgain[1].value.compress && (keysAgain[0].curve == keys[0].curve),
      "IK keys and their curves survive a save"
   );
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

   // A part faded to 40 % by its colour keys keeps its shape and its fade.
   Image faded = render;
   for (Rgba& pixel : faded.pixels)
   {
      pixel.a = static_cast<uint8_t>(pixel.a * 2 / 5);
   }
   const Image fadedSprite = shrinkToSprite(faded, palette, settings);
   check((fadedSprite.at(2, 2).a == 102) && (fadedSprite.at(2, 2).r == red.r), "a faded part stays visible, partly transparent");
   check((fadedSprite.at(1, 1).a == 102) && (fadedSprite.at(1, 1).r == black.r), "its outline fades with it");
   check(fadedSprite.at(0, 0).a == 0, "around it stays empty");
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
   check(near(half.bones[5].position.x, contact.bones[6].position.x), "mirrored, the front foot is where the back foot was");
   check(near(half.bones[6].position.x, contact.bones[5].position.x), "and the back foot where the front foot was");
   const Pose end = samplePose(rig, walk, 8);
   check(near(end.bones[5].position.x, contact.bones[5].position.x), "the loop is closed on the first pose");

   insertFrames(walk, 2, 2);
   check((walk.frameCount == 10) && walk.hasKeyAt(6) && !walk.hasKeyAt(4), "inserting frames shifts later keys");
   deleteFrames(walk, 2, 2);
   check((walk.frameCount == 8) && walk.hasKeyAt(4), "deleting frames shifts them back");
   check(counterpartName("upperarm_front") == "upperarm_back", "front pairs with back");
   check(counterpartName("torso") == "torso", "unpaired bones stay");
}

void testMirrorIk()
{
   const Rig rig = makeLegRig();  // the front knee is rigged bending one way, the back knee the other
   Pose pose = setupPose(rig);
   pose.ik[0] = {.mix = 0.5, .softness = 10, .bendPositive = false, .compress = true, .stretch = true};
   const Pose mirrored = mirroredPose(rig, pose);
   const IkValue& back = mirrored.ik[1];
   check(
      near(back.mix, 0.5) && near(back.softness, 10) && back.stretch && back.compress, "mirroring hands every IK setting to the other limb"
   );
   check(back.bendPositive, "a knee flipped against its setup flips the other knee against its own setup");
   const IkValue& front = mirrored.ik[0];
   check(front.bendPositive && near(front.mix, 1) && !front.stretch, "the other limb's unflipped settings come back in its own setup bend");

   Animation walk = newCycle("walk", 8, 80);
   keyPose(rig, walk, 0, pose, KeyScope::Everything);
   mirrorFirstHalf(rig, walk);
   const Pose half = samplePose(rig, walk, 4);
   check(
      near(half.ik[1].softness, 10) && half.ik[1].stretch && half.ik[1].bendPositive, "the mirrored half carries the IK settings and bend"
   );
}

// A character drawn in a stride: the second step has to look like the first, not like the first plus
// the distance between the resting feet.
void testMirrorFromAStride()
{
   const Rig rig = Project::open(EXAMPLE_PROJECT_FILE)->spine.rig;
   Pose pose = setupPose(rig);
   const auto bone = [&](const char* name) { return rig.findBone(name); };
   pose.bones[bone("ik_foot_front")].position.x = 60;
   pose.bones[bone("ik_foot_back")].position.x = -90;
   pose.bones[bone("upperarm_front")].rotation = 160;
   const Pose mirrored = mirroredPose(rig, pose);
   check(
      near(mirrored.bones[bone("ik_foot_back")].position.x, 60) && near(mirrored.bones[bone("ik_foot_front")].position.x, -90),
      "mirrored, each foot is where the other one was, so both steps are equally long"
   );
   check(near(std::remainder(mirrored.bones[bone("upperarm_back")].rotation - 160, 360.0), 0), "and an arm points where the other arm did");
   const Pose again = mirroredPose(rig, mirrored);
   check(near(again.bones[bone("ik_foot_front")].position.x, 60), "mirroring twice gives the first pose back");
   check(counterpartName("near_arm") == "far_arm", "near and far limbs belong together like front and back ones");
}

// The ninja's front knee is drawn a touch to the other side than it bends: moving the root, which
// changes no leg, must not turn it around in her animations.
void testMovedRootKeepsKnees()
{
   Rig rig = Project::open(EXAMPLE_PROJECT_FILE)->spine.rig;
   const Rig before = rig;
   movePivot(rig, rootBone(rig), {60, 30});
   fitIkTargetsToChains(rig, before);
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      check(
         rig.ikConstraints[i].setup.bendPositive == before.ikConstraints[i].setup.bendPositive,
         "moving the root keeps the bend of " + rig.ikConstraints[i].name
      );
   }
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

// Two slots, a torso and a head; the "armour" skin has its own torso and nothing else.
Rig makeSkinnedRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.slots.push_back({"torso", 0, "torso", {{.name = "torso", .width = 4, .height = 4}}});
   rig.slots.push_back({"head", 0, "head", {{.name = "head", .width = 4, .height = 4}}});
   Skin armour;
   armour.name = "armour";
   armour.set(0, {.name = "torso", .path = "torso_armour", .width = 4, .height = 4});
   rig.skins.push_back(armour);
   return rig;
}

Image filledImage(int width, int height, Rgba color)
{
   Image image(width, height);
   image.clear(color);
   return image;
}

void testSkinResolution()
{
   const Rig rig = makeSkinnedRig();
   check(rig.findSkin("default") == defaultSkin, "\"default\" names the default skin");
   check(rig.findSkin("armour") == 0, "skins are found by name");
   check(!rig.findSkin("gold").has_value(), "an unknown skin is not found");
   check(rig.resolveAttachment(0, "torso", 0)->imageName() == "torso_armour", "a skin shows its own part");
   check(rig.resolveAttachment(1, "head", 0)->imageName() == "head", "a part the skin lacks falls back to the default skin");
   check(rig.resolveAttachment(0, "torso", defaultSkin)->imageName() == "torso", "the default skin shows the rig's own part");
   check(uniqueSkinName(rig, "armour") == "armour 2", "a new skin never takes a used name");

   Skin swapped = rig.skins[0];
   swapped.remove(0, "torso");
   check(swapped.find(0, "torso") == nullptr, "removing a skin's part shows the default one again");

   const Image small(4, 4);
   const Image wide(8, 4);
   const RegionAttachment base{.name = "torso", .position = {3, 5}, .width = 40, .height = 40};
   const RegionAttachment part = swappedPart(base, &small, "torso_wide", &wide);
   check(
      (part.imageName() == "torso_wide") && near(part.width, 80) && near(part.height, 40) && near(part.position.y, 5),
      "a swapped part keeps its place and sizes to its image at the same scale"
   );

   // Rendering: red default torso, blue armour torso, both drawn at the canvas centre.
   const std::map<std::string, Image> images{
      {"torso", filledImage(4, 4, {255, 0, 0, 255})},
      {"torso_armour", filledImage(4, 4, {0, 0, 255, 255})},
      {"head", Image()},
   };
   const ImageLookup lookup = [&images](const std::string& name) { return &images.at(name); };
   RenderOptions options;
   options.view.d = -1;
   options.view.tx = 4;
   options.view.ty = 4;
   const Pose pose = setupPose(rig);
   const WorldPose world = solveWorld(rig, pose);
   Image plain(8, 8);
   renderPose(rig, pose, world, lookup, options, plain);
   options.skin = 0;
   Image armoured(8, 8);
   renderPose(rig, pose, world, lookup, options, armoured);
   check((plain.at(4, 4).r == 255) && (armoured.at(4, 4).b == 255), "rendering shows the chosen skin's images");
}

void testSkinRoundTrip()
{
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00", "images": "./parts/"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "torso", "bone": "root", "attachment": "torso"}, {"name": "head", "bone": "root", "attachment": "head"}],
      "skins": [
         {"name": "default", "attachments": {"torso": {"torso": {"width": 20, "height": 30}}, "head": {"head": {"width": 10, "height": 10}}}},
         {"name": "armour", "bones": ["root"], "attachments": {
            "torso": {"torso": {"path": "torso_armour", "x": 2, "width": 22, "height": 30},
                      "shape": {"type": "boundingbox", "vertexCount": 3, "vertices": [0, 0, 1, 0, 0, 1]}}}}
      ],
      "animations": {"blink": {"slots": {"head": {"attachment": [{"name": "head"}, {"time": 0.1, "name": "head_blink"}]}}}}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("skins.json", json), {});
   check(loaded.ok && (loaded.document.rig.skins.size() == 1), "skins besides the default one load");
   if (!loaded.ok || loaded.document.rig.skins.empty())
   {
      return;
   }
   const RegionAttachment* torso = loaded.document.rig.skins[0].find(0, "torso");
   check(
      (torso != nullptr) && (torso->imageName() == "torso_armour") && near(torso->position.x, 2),
      "a skin's parts load with their image and place"
   );
   check(toSpineJson(loaded.document)["skins"] == loaded.document.original["skins"], "untouched skins keep their text");

   SpineDocument edited = loaded.document;
   edited.rig.skins[0].set(1, {.name = "head", .path = "helmet", .width = 12, .height = 12});
   edited.rig.skins.push_back({.name = "red team", .attachments = {{0, {.name = "torso", .path = "torso_red", .width = 20, .height = 30}}}}
   );
   const auto saved = toSpineJson(edited);
   const SpineLoadResult reloaded = loadSpineJson(writeTemporary("skins_saved.json", saved.dump()), {});
   const Rig& rig = reloaded.document.rig;
   check(reloaded.ok && (rig.skins.size() == 2), "new skins are saved");
   check(
      (rig.resolveAttachment(1, "head", 0) != nullptr) && (rig.resolveAttachment(1, "head", 0)->imageName() == "helmet"),
      "a new part of a skin is saved"
   );
   check(rig.resolveAttachment(0, "torso", 1)->imageName() == "torso_red", "a new skin's parts are saved");
   check(rig.resolveAttachment(1, "head", 1)->imageName() == "head", "a new skin still falls back to the default parts");
   check(saved["skins"][1]["attachments"]["torso"].contains("shape"), "attachments this editor does not edit survive a save");
   check(saved["skins"][1].contains("bones"), "a skin's bone list survives a save");

   SpineDocument removed = loaded.document;
   removed.rig.skins.clear();
   check(toSpineJson(removed)["skins"].size() == 1, "a deleted skin is gone from the saved file");

   const std::string spine3 = R"({
      "bones": [{"name": "root"}],
      "slots": [{"name": "torso", "bone": "root", "attachment": "torso"}],
      "skins": {"default": {"torso": {"torso": {"width": 20, "height": 30}}}, "gold": {"torso": {"torso": {"path": "torso_gold", "width": 20, "height": 30}}}}
   })";
   const SpineLoadResult old = loadSpineJson(writeTemporary("skins3.json", spine3), {});
   check(
      old.ok && (old.document.rig.skins.size() == 1) && (old.document.rig.resolveAttachment(0, "torso", 0)->imageName() == "torso_gold"),
      "Spine 3 skins load"
   );
   check(old.ok && toSpineJson(old.document)["skins"].is_object(), "Spine 3 skins are saved in their own layout");
}

// A Spine file without a Kinetik project file has no sprite cell; the frame still shows all of it.
void testPlainSpineFitsCell()
{
   const auto folder = testTempRoot() / "plain_spine_cell";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   constexpr int partWidth = 600;
   constexpr int partHeight = 200;
   savePng(filledImage(partWidth, partHeight, {200, 40, 40, 255}), folder / "parts" / "body.png");
   std::ofstream(folder / "dragon.json") << R"({
      "skeleton": {"images": "./parts/"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "body", "bone": "root", "attachment": "body"}],
      "skins": [{"name": "default", "attachments": {"body": {"body": {"x": 250, "y": 100, "width": 600, "height": 200}}}}],
      "animations": {"walk": {"bones": {"root": {"translate": [{"x": 0}, {"time": 0.5, "x": 80}]}}}}
   })";
   const auto project = Project::open(folder / "dragon.json");
   check(project.has_value(), "a plain Spine file opens");
   if (!project)
   {
      return;
   }
   const Animation& walk = project->spine.animations[0];
   bool isWholeInEveryFrame = true;
   for (int frame = 0; frame < walk.frameCount; ++frame)
   {
      const Pose pose = framePose(project->spine.rig, walk, frame);
      const Image large = renderLarge(*project, pose, project->cellOf(&walk), defaultSkin);
      const auto opaque = std::ranges::count_if(large.pixels, [](const Rgba& p) { return p.a > 0; });
      isWholeInEveryFrame = isWholeInEveryFrame && (opaque >= (partWidth * partHeight));
   }
   check(isWholeInEveryFrame, "the cell of a plain Spine file fits the whole skeleton in every frame");
}

void testSkinExport()
{
   const auto folder = testTempRoot() / "skin_export";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   savePng(filledImage(64, 64, {200, 40, 40, 255}), folder / "parts" / "torso.png");
   savePng(filledImage(64, 64, {40, 40, 200, 255}), folder / "parts" / "torso_blue.png");
   std::ofstream(folder / "rig.json") << R"({
      "skeleton": {"images": "./parts/"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "torso", "bone": "root", "attachment": "torso"}],
      "skins": [{"name": "default", "attachments": {"torso": {"torso": {"y": 32, "width": 64, "height": 64}}}},
                {"name": "blue", "attachments": {"torso": {"torso": {"path": "torso_blue", "y": 32, "width": 64, "height": 64}}}}],
      "animations": {"idle": {}}
   })";
   auto project = Project::open(folder / "rig.json");
   check(project.has_value(), "a project with skins opens");
   if (!project)
   {
      return;
   }
   ExportSettings& e = project->settings.exports;
   e.engineSpriteset = false;
   e.asepriteSheet = false;
   e.gifs = false;
   e.spriteFrames = true;
   check(skinsToExport(*project, 0) == std::vector<int>{0}, "an export writes the shown skin");
   e.everySkin = true;
   const std::vector<int> skins = skinsToExport(*project, 0);
   check(skins == std::vector<int>({defaultSkin, 0}), "\"every skin\" exports the default skin and every other one");
   const ExportReport report = exportAnimations(*project, {&project->spine.animations[0]}, skins);
   check(report.errors.empty(), "every skin exports without errors");
   const auto plain = loadPng(folder / "export" / "frames" / "idle" / "idle_00.png");
   const auto blue = loadPng(folder / "export" / "blue" / "frames" / "idle" / "idle_00.png");
   check(plain && blue, "the default skin goes to the export folder, another skin into a folder of its name");
   check(plain && blue && (plain->pixels != blue->pixels), "each skin's frames show its own images");
}

// A format from outside, as a plugin would add one: a text file per animation.
class FrameCountExporter : public Exporter
{
public:
   std::string_view id() const override
   {
      return "frame_count";
   }

   std::string_view label() const override
   {
      return "Frame count per animation";
   }

   std::vector<std::string_view> fileKinds() const override
   {
      return {".txt"};
   }

   bool isChosen(const ExportSettings& settings) const override
   {
      return settings.sheetName == "counted";
   }

   void setChosen(ExportSettings&, bool) const override
   {
   }

   void exportAnimation(ExportJob& job, const Animation& animation) const override
   {
      const auto path = job.folder() / (animation.name + ".txt");
      std::ofstream(path) << animation.frameCount;
      job.record(true, path);
   }
};

void testExporterRegistry()
{
   std::vector<std::string_view> ids;
   for (const auto& exporter : exporters())
   {
      check(!exporter->label().empty() && !exporter->fileKinds().empty(), "every export format has a label and file kinds");
      check(std::ranges::find(ids, exporter->id()) == ids.end(), "export format ids are unique");
      ids.push_back(exporter->id());
      ExportSettings settings;
      exporter->setChosen(settings, true);
      const bool isChosenAfterChoosing = exporter->isChosen(settings);
      exporter->setChosen(settings, false);
      check(isChosenAfterChoosing && !exporter->isChosen(settings), "choosing an export format is kept in the settings");
   }
   check((findExporter("gif") != nullptr) && (findExporter("nothing") == nullptr), "export formats are found by id");

   const auto folder = testTempRoot() / "exporter_registry";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   savePng(filledImage(16, 16, {200, 40, 40, 255}), folder / "parts" / "torso.png");
   std::ofstream(folder / "rig.json") << R"({
      "skeleton": {"images": "./parts/"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "torso", "bone": "root", "attachment": "torso"}],
      "skins": [{"name": "default", "attachments": {"torso": {"torso": {"y": 8, "width": 16, "height": 16}}}}],
      "animations": {"idle": {}}
   })";
   auto project = Project::open(folder / "rig.json");
   check(project.has_value(), "a project for the export formats opens");
   if (!project)
   {
      return;
   }
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project->settings.exports, exporter->id() == "gif");
   }
   const std::vector<const Animation*> animations{&project->spine.animations[0]};
   const ExportReport gifOnly = exportAnimations(*project, animations, {defaultSkin});
   check(
      gifOnly.errors.empty() && (gifOnly.written.size() == 1) && (gifOnly.written[0].extension() == ".gif"),
      "an export writes only the chosen formats"
   );
   if (gifOnly.written.size() == 1)
   {
      const auto fileBytes = [](const std::filesystem::path& path)
      { return std::string(std::istreambuf_iterator<char>(std::ifstream(path, std::ios::binary).rdbuf()), {}); };
      const std::string firstGif = fileBytes(gifOnly.written[0]);
      exportAnimations(*project, animations, {defaultSkin});
      check(!firstGif.empty() && (fileBytes(gifOnly.written[0]) == firstGif), "exporting a GIF twice writes the same file");
      check(firstGif.find("NETSCAPE2.0") != std::string::npos, "an exported GIF loops forever");
   }

   // The progress counts each animation written and, for a sprite sheet, each animation drawn into it first.
   JobProgress gifProgress;
   exportAnimations(*project, animations, {defaultSkin}, chosenExporters(project->settings.exports), gifProgress);
   check((gifProgress.done == 1) && (gifProgress.total == 1), "a GIF export counts one step per animation");
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project->settings.exports, exporter->id() == "engine");
   }
   JobProgress sheetProgress;
   exportAnimations(*project, animations, {defaultSkin}, chosenExporters(project->settings.exports), sheetProgress);
   check((sheetProgress.done == 2) && (sheetProgress.total == 2), "a sprite sheet export counts drawing the sheet too");
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project->settings.exports, exporter->id() == "gif");
   }

   addExporter(std::make_unique<FrameCountExporter>());
   project->settings.exports.sheetName = "counted";
   const ExportReport counted = exportAnimations(*project, animations, {defaultSkin});
   check(
      (counted.written.size() == 2) && (counted.written[1].filename() == "idle.txt") && std::filesystem::exists(counted.written[1]),
      "an added export format runs with the built-in ones"
   );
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
   const OrderedJson saved = toSpineJson(project->spine);
   const OrderedJson& original = project->spine.original;
   check(
      (saved["slots"] == original["slots"]) && (saved.value("skins", OrderedJson()) == original.value("skins", OrderedJson())) &&
         (saved.contains("events") == original.contains("events")),
      "saving an unchanged project keeps its slots, skins and events as they were"
   );
}
}  // namespace

// Keys at frames 0, 4 and 8 on bone 1's rotation, and at 4 on bone 2's rotation.
Animation makeDopesheetAnimation()
{
   Animation a;
   a.frameCount = 12;
   setKey(a.bones[1].rotate, 0, 10.0);
   setKey(a.bones[1].rotate, 4, 20.0);
   setKey(a.bones[1].rotate, 8, 30.0);
   setKey(a.bones[2].rotate, 4, 40.0);
   return a;
}

std::vector<int> rotateFrames(const Animation& a, int bone)
{
   std::vector<int> frames;
   if (a.bones.contains(bone))
   {
      for (const auto& k : a.bones.at(bone).rotate)
      {
         frames.push_back(k.frame);
      }
   }
   return frames;
}

// Offsetting a closed loop's row plays the same cycle, `offset` frames later, and keeps the loop closed.
void testOffsetCycle(int offset)
{
   Animation a = makeDopesheetAnimation();
   setKey(a.bones[1].rotate, a.frameCount, 10.0);
   const Animation before = a;
   const KeySelection row = keysOfSelectedChannels(a, {{Channel::Rotate, 1, 4}});
   check(row.size() == 4, "a key selects its whole row for an offset");
   moveSelectedKeys(a, row, offset);
   bool isSameCycle = true;
   for (int f = 0; f <= a.frameCount; ++f)
   {
      const double original = *sampleKeys(before.bones.at(1).rotate, wrapFrame(f - offset, a.frameCount));
      isSameCycle = isSameCycle && near(*sampleKeys(a.bones[1].rotate, f), original);
   }
   const auto& keys = a.bones[1].rotate;
   const std::string by = " (by " + std::to_string(offset) + ")";
   check(isSameCycle, "an offset cycle plays the same motion, shifted" + by);
   check(
      (keys.front().frame == 0) && (keys.back().frame == a.frameCount) && near(keys.front().value, keys.back().value),
      "an offset loop stays closed" + by
   );
   check(rotateFrames(a, 2) == std::vector<int>{4}, "other rows keep their keys" + by);
}

void testKeyEdits()
{
   Animation a = makeDopesheetAnimation();
   KeySelection moved = moveSelectedKeys(a, {{Channel::Rotate, 1, 4}, {Channel::Rotate, 1, 8}}, 2);
   check(rotateFrames(a, 1) == std::vector<int>{0, 6, 10}, "moving keys keeps their spacing");
   check(near(*sampleKeys(a.bones[1].rotate, 6.0), 20.0), "a moved key keeps its value");
   check(moved.contains({Channel::Rotate, 1, 10}), "the moved keys stay selected");
   check(rotateFrames(a, 2) == std::vector<int>{4}, "unselected keys stay where they are");

   a = makeDopesheetAnimation();
   a.loopMode = LoopMode::Once;
   moveSelectedKeys(a, {{Channel::Rotate, 1, 8}}, 20);
   check(rotateFrames(a, 1) == std::vector<int>{0, 4, 12}, "in an animation played once, moving stops at the loop end");
   moveSelectedKeys(a, {{Channel::Rotate, 1, 12}}, -8);
   check(
      (rotateFrames(a, 1) == std::vector<int>{0, 4}) && near(a.bones[1].rotate[1].value, 30.0), "a moved key replaces the key it lands on"
   );

   a = makeDopesheetAnimation();
   moveSelectedKeys(a, {{Channel::Rotate, 1, 8}}, 6);
   check(
      (rotateFrames(a, 1) == std::vector<int>{0, 2, 4}) && near(a.bones[1].rotate[1].value, 30.0),
      "in a loop, keys moved past the end wrap to the start"
   );

   testOffsetCycle(2);
   testOffsetCycle(-3);

   a = makeDopesheetAnimation();
   scaleKeyTiming(a, {{Channel::Rotate, 1, 0}, {Channel::Rotate, 1, 4}, {Channel::Rotate, 1, 8}}, 0, 0.5);
   check(rotateFrames(a, 1) == std::vector<int>{0, 2, 4}, "squashing halves the time between keys");
   scaleKeyTiming(a, {{Channel::Rotate, 1, 0}, {Channel::Rotate, 1, 2}, {Channel::Rotate, 1, 4}}, 0, 2.0);
   check(rotateFrames(a, 1) == std::vector<int>{0, 4, 8}, "stretching doubles the time between keys");

   a = makeDopesheetAnimation();
   deleteKeys(a, {{Channel::Rotate, 1, 4}, {Channel::Rotate, 2, 4}});
   check(rotateFrames(a, 1) == std::vector<int>{0, 8}, "deleting removes only the selected keys");
   check(!a.bones.contains(2), "a bone without keys left has no row");

   a = makeDopesheetAnimation();
   const KeyClipboard copied = copyKeys(a, {{Channel::Rotate, 1, 4}, {Channel::Rotate, 1, 8}});
   const KeySelection pasted = pasteKeys(a, copied, 9, std::nullopt);
   check(rotateFrames(a, 1) == std::vector<int>{0, 4, 8, 9}, "pasting puts the first key on the frame, keys past the end are left out");
   check(near(a.bones[1].rotate[3].value, 20.0) && (pasted.size() == 1), "pasted keys keep their values");
   pasteKeys(a, copied, 0, 2);
   check(
      (rotateFrames(a, 2) == std::vector<int>{0, 4}) && near(a.bones[2].rotate[0].value, 20.0), "keys of one bone paste onto another bone"
   );

   a = makeDopesheetAnimation();
   const Curve stepped{CurveType::Stepped};
   setEasing(a, {{Channel::Rotate, 1, 4}}, stepped);
   check((a.bones[1].rotate[1].curve == stepped) && !(a.bones[1].rotate[0].curve == stepped), "easing changes only the selected keys");
   check(sharedEasing(a, {{Channel::Rotate, 1, 4}}) == stepped, "the easing menu shows the easing of the selected key");
   check(
      !sharedEasing(a, {{Channel::Rotate, 1, 0}, {Channel::Rotate, 1, 4}}).has_value(), "keys with different easings show none as current"
   );
   check(keysOnFrame(a, 4).size() == 2, "a column holds the keys of every bone on that frame");
   check(existingKeys(a, {{Channel::Rotate, 1, 5}, {Channel::Rotate, 1, 4}}).size() == 1, "a selection forgets keys that are gone");
}

// Two bones; "idle" turns both, "run" turns only the first, "punch" turns only the second.
// Each animation holds one value for 10 frames of 0.1 s (1 s in all).
std::vector<Animation> makeMixerAnimations()
{
   const auto holding = [](const char* name, std::map<int, double> rotations)
   {
      Animation animation;
      animation.name = name;
      animation.frameCount = 10;
      animation.frameMilliseconds = 100;
      for (const auto& [bone, degrees] : rotations)
      {
         animation.bones[bone].rotate = {{0, degrees, {}}};
      }
      return animation;
   };
   return {holding("idle", {{0, 10}, {1, 10}}), holding("run", {{0, 50}}), holding("punch", {{1, 90}})};
}

void testMixer()
{
   Rig rig;
   rig.bones.push_back({"body", -1, {0, 0}, 0, {1, 1}, 10, ""});
   rig.bones.push_back({"arm", 0, {10, 0}, 0, {1, 1}, 10, ""});
   const std::vector<Animation> animations = makeMixerAnimations();
   constexpr int idle = 0;
   constexpr int run = 1;
   constexpr int punch = 2;

   const std::vector<MixTrack> idleThenRun{{{{idle, 0.2}, {run, 0.2}}, 1.0}};
   check(near(trackSeconds(animations, idleThenRun[0]), 2.0), "a track lasts as long as its steps played once");
   const Pose before = mixTracks(rig, animations, idleThenRun, 0.5);
   check(near(before.bones[0].rotation, 10), "the first animation plays alone until the next one starts");
   const Pose halfway = mixTracks(rig, animations, idleThenRun, 1.1);
   check(near(halfway.bones[0].rotation, 30), "halfway through a crossfade a bone is halfway between both animations");
   check(near(halfway.bones[1].rotation, 5), "a bone the next animation does not key fades back to the setup pose");
   const Pose after = mixTracks(rig, animations, idleThenRun, 1.5);
   check(near(after.bones[0].rotation, 50) && near(after.bones[1].rotation, 0), "after the crossfade only the new animation shows");
   check(near(mixTracks(rig, animations, idleThenRun, 7.5).bones[0].rotation, 50), "the last animation keeps looping");

   const std::vector<MixTrack> runAndPunch{{{{run, 0.2}}, 1.0}, {{{punch, 0.2}}, 1.0}};
   const Pose layered = mixTracks(rig, animations, runAndPunch, 0.5);
   check(near(layered.bones[0].rotation, 50), "a higher track leaves the bones it does not key to the track below");
   check(near(layered.bones[1].rotation, 90), "a higher track overrides the bones it keys");

   const std::vector<MixTrack> idleAndPunch{{{{idle, 0.2}}, 1.0}, {{{punch, 0.2}}, 0.25}};
   check(near(mixTracks(rig, animations, idleAndPunch, 0.5).bones[1].rotation, 30), "track alpha blends the override with the track below");

   Rig constrained = rig;
   constrained.transformConstraints.push_back({.name = "follow", .bones = {1}, .target = 0});
   std::vector<Animation> leaning = animations;
   leaning[run].bones[0].shear = {{0, Vec2{0, 40}, {}}};
   leaning[run].transforms[0] = {{0, TransformMix{.rotate = 0, .x = 0, .y = 0, .scaleX = 0, .scaleY = 0, .shearY = 0}, {}}};
   const Pose leaningHalfway = mixTracks(constrained, leaning, idleThenRun, 1.1);
   check(near(leaningHalfway.bones[0].shear.y, 20), "halfway through a crossfade a bone is halfway to the new shear");
   check(near(leaningHalfway.transforms[0].rotate, 0.5), "halfway through a crossfade a transform constraint is halfway to its new mix");
}

// --- Rig mode: building a character from images ----------------------------------------------

// Where the top-left corner of a part's image lands in the setup pose, IK included.
Vec2 imageCorner(const Rig& rig, int slot)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   const RegionAttachment& image = rig.slots[slot].attachments.at(0);
   const Affine placed = world.bones[rig.slots[slot].bone] * Affine::fromTransform(image.position, image.rotation, image.scale);
   return placed.apply({-image.width / 2.0, image.height / 2.0});
}

bool samePoint(Vec2 a, Vec2 b, double tolerance = 0.01)
{
   return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance);
}

// Every image's corner, to check that an edit leaves the picture as it was.
std::vector<Vec2> allImageCorners(const Rig& rig)
{
   std::vector<Vec2> corners;
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      corners.push_back(imageCorner(rig, static_cast<int>(slot)));
   }
   return corners;
}

bool sameCorners(const std::vector<Vec2>& a, const std::vector<Vec2>& b)
{
   bool same = a.size() == b.size();
   for (size_t i = 0; same && (i < a.size()); ++i)
   {
      same = samePoint(a[i], b[i]);
   }
   return same;
}

bool hasParentsFirst(const Rig& rig)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      if (rig.bones[i].parent >= static_cast<int>(i))
      {
         return false;
      }
   }
   return true;
}

int boneOfPart(const Rig& rig, const char* part)
{
   return rig.slots[rig.findSlot(part)].bone;
}

// A torso with an arm hanging down its side: upper arm, forearm and hand, connected.
// Adds a torso with an arm to `project`; with images, they are added as part images too.
void addArm(Project& project, bool withImages = false)
{
   if (withImages)
   {
      for (const auto& [name, width, height] : {std::tuple{"torso", 100, 200}, {"upperarm", 30, 80}, {"forearm", 30, 70}, {"hand", 30, 30}})
      {
         project.addImage(name, filledImage(width, height, {200, 80, 60, 255}));
      }
   }
   addPart(project, "torso", 100, 200, {0, 300});
   addPart(project, "upperarm", 30, 80, {60, 330});
   addPart(project, "forearm", 30, 70, {60, 260});
   addPart(project, "hand", 30, 30, {60, 210});
   Rig& rig = project.spine.rig;
   movePivot(rig, boneOfPart(rig, "upperarm"), {60, 370});
   movePivot(rig, boneOfPart(rig, "forearm"), {60, 290});
   movePivot(rig, boneOfPart(rig, "hand"), {60, 225});
   setParent(project, boneOfPart(rig, "upperarm"), boneOfPart(rig, "torso"));
   setParent(project, boneOfPart(rig, "forearm"), boneOfPart(rig, "upperarm"));
   setParent(project, boneOfPart(rig, "hand"), boneOfPart(rig, "forearm"));
}

Project makeArmProject()
{
   Project project;
   addArm(project);
   return project;
}

void testRigParts()
{
   Project project;
   project.poses.push_back({"rest", setupPose(project.spine.rig)});
   const int torso = addPart(project, "torso", 100, 200, {10, 300});
   const Rig& rig = project.spine.rig;
   check((rig.bones.size() == 2) && (rig.bones[0].parent < 0), "the first part brings a root bone");
   check(samePoint(imageCorner(rig, torso), {-40, 400}), "a dropped image is centred where it was dropped");
   const int second = addPart(project, "torso", 100, 200, {200, 300});
   check((second == 1) && (rig.slots[second].name == "torso_2"), "a new part goes on top and gets a name of its own");
   check(
      (project.poses[0].pose.bones.size() == rig.bones.size()) && (project.poses[0].pose.attachments.size() == rig.slots.size()),
      "saved poses grow with the rig"
   );

   const std::vector<Vec2> before = allImageCorners(rig);
   const int bone = rig.slots[torso].bone;
   const Vec2 tip = solveWorld(rig, setupPose(rig)).tip(bone, rig.bones[bone].length);
   movePivot(project.spine.rig, bone, {10, 380});
   const WorldPose world = solveWorld(rig, setupPose(rig));
   check(sameCorners(before, allImageCorners(rig)), "moving a pivot leaves the image in place");
   check(
      samePoint(world.origin(bone), {10, 380}) && samePoint(world.tip(bone, rig.bones[bone].length), tip),
      "moving a pivot keeps the bone's tip where it was"
   );
   aimBone(project.spine.rig, bone, {80, 380});
   check(sameCorners(before, allImageCorners(rig)), "turning a bone in Rig mode leaves the image in place");

   moveBone(project.spine.rig, bone, {110, 380});
   check(samePoint(imageCorner(rig, torso), before[0] + Vec2{100, 0}), "moving a part moves its image");

   check(renamePart(project.spine.rig, torso, "body") && (rig.bones[bone].name == "body"), "renaming a part renames its own bone");
   check(!renamePart(project.spine.rig, torso, "torso_2") && (rig.slots[torso].name == "body"), "a part cannot take a name in use");
}

// The root is the character's ground point: placing it leaves the pictures, hands and feet in place.
void testMovingTheRoot()
{
   Project project = makeArmProject();
   Rig& rig = project.spine.rig;
   markLimbEnd(project, boneOfPart(rig, "hand"));
   const std::vector<Vec2> before = allImageCorners(rig);
   movePivot(rig, rootBone(rig), {25, 200});
   fitIkTargetsToChains(rig);
   check(samePoint(solveWorld(rig, setupPose(rig)).origin(rootBone(rig)), {25, 200}), "the root can be moved");
   check(sameCorners(before, allImageCorners(rig)), "moving the root leaves the character in place");
}

void testRigParents()
{
   Project project = makeArmProject();
   const Rig& rig = project.spine.rig;
   check(rig.bones[boneOfPart(rig, "hand")].parent == boneOfPart(rig, "forearm"), "dropping a part on another attaches it");
   check(!setParent(project, boneOfPart(rig, "torso"), boneOfPart(rig, "hand")), "a part cannot hang below its own hand");

   // A head made before the neck it hangs on: the bones are put in order, the keys follow.
   const int head = addPart(project, "head", 80, 80, {0, 450});
   const int neck = addPart(project, "neck", 20, 30, {0, 405});
   Animation nod;
   nod.name = "nod";
   nod.bones[rig.slots[head].bone].rotate = {{0, 15.0, {}}};
   project.spine.animations.push_back(nod);
   const std::vector<Vec2> before = allImageCorners(rig);
   check(setParent(project, rig.slots[head].bone, rig.slots[neck].bone), "a part can hang on one made after it");
   check(hasParentsFirst(rig), "bones stay ordered parents first");
   check(sameCorners(before, allImageCorners(rig)), "attaching parts leaves every image in place");
   const auto& keys = project.spine.animations[0].bones;
   check((keys.size() == 1) && (keys.begin()->first == rig.findBone("head")), "keys stay with their bone when bones are reordered");
}

// A robot built from its pictures as an artist builds it: a wide hip, a torso, a wide head and
// an arm, each joint placed, the arm hung on before the head. Hip, torso and head point up, the
// arm down, and the torso aims at the neck, not at the shoulder.
void testRigBonesFollowPictures()
{
   Project project;
   addPart(project, "pelvis", 160, 70, {0, 290});
   addPart(project, "torso", 200, 200, {0, 400});
   addPart(project, "head", 260, 220, {0, 600});
   addPart(project, "upperarm", 80, 150, {120, 440});
   addPart(project, "boot", 130, 90, {40, 40});
   Rig& rig = project.spine.rig;
   movePivot(rig, boneOfPart(rig, "torso"), {0, 320});
   movePivot(rig, boneOfPart(rig, "head"), {0, 500});
   movePivot(rig, boneOfPart(rig, "upperarm"), {120, 500});
   movePivot(rig, boneOfPart(rig, "boot"), {20, 70});
   hangOn(project, boneOfPart(rig, "torso"), boneOfPart(rig, "pelvis"));
   hangOn(project, boneOfPart(rig, "upperarm"), boneOfPart(rig, "torso"));
   const auto direction = [&rig](const char* part)
   {
      const WorldPose world = setupWorldWithoutIk(rig);
      const int bone = boneOfPart(rig, part);
      return directionDegrees(world.tip(bone, rig.bones[bone].length) - world.origin(bone));
   };
   const auto pointsUp = [&](const char* part) { return std::abs(direction(part) - 90.0) < 1.0; };
   const auto pointsDown = [&](const char* part) { return std::abs(direction(part) + 90.0) < 1.0; };
   check(pointsUp("pelvis") && pointsUp("head"), "a wide part's bone points up, also once its joint is placed");
   check(pointsDown("upperarm") && pointsDown("boot"), "a part turning at its top end points down through its picture");
   check(pointsUp("torso"), "a shoulder hung on the torso first does not turn the torso towards it");
   hangOn(project, boneOfPart(rig, "head"), boneOfPart(rig, "torso"));
   const WorldPose world = setupWorldWithoutIk(rig);
   const int torso = boneOfPart(rig, "torso");
   check(pointsUp("torso") && samePoint(world.tip(torso, rig.bones[torso].length), {0, 500}), "the torso's bone reaches up to the neck");
}

void testRigLimbs()
{
   Project project = makeArmProject();
   Rig& rig = project.spine.rig;
   const int hand = boneOfPart(rig, "hand");
   const std::vector<Vec2> before = allImageCorners(rig);
   const int constraint = markLimbEnd(project, hand);
   check(constraint >= 0, "marking a hand sets up IK for the arm");
   if (constraint < 0)
   {
      return;
   }
   const IkConstraintData& ik = rig.ikConstraints[constraint];
   check(
      (ik.bones == std::vector<int>{boneOfPart(rig, "upperarm"), boneOfPart(rig, "forearm")}) &&
         (limbEndConstraint(rig, hand) == constraint),
      "the IK chain is the two bones above the hand"
   );
   check(sameCorners(before, allImageCorners(rig)) && ikKeepsSetupPose(rig), "marking a hand moves nothing");

   Pose reaching = setupPose(rig);
   reaching.bones[ik.target].position = reaching.bones[ik.target].position + Vec2{20, 10};
   const WorldPose world = solveWorld(rig, reaching);
   check(samePoint(world.origin(hand), world.origin(ik.target)), "dragging the target brings the hand along");

   check(markLimbEnd(project, boneOfPart(rig, "torso")) < 0, "a part without two bones above it is no hand");
   const size_t bones = rig.bones.size();
   unmarkLimbEnd(project, hand);
   check(rig.ikConstraints.empty() && (rig.bones.size() == bones - 1), "unmarking a hand removes its IK and target");
}

void testRigDeleting()
{
   Project project = makeArmProject();
   Rig& rig = project.spine.rig;
   markLimbEnd(project, boneOfPart(rig, "hand"));
   Animation wave;
   wave.name = "wave";
   wave.bones[boneOfPart(rig, "hand")].rotate = {{0, 30.0, {}}};
   wave.attachments[rig.findSlot("hand")] = {{0, AttachmentName("hand"), {CurveType::Stepped, {}}}};
   project.spine.animations.push_back(wave);
   const Vec2 handCorner = imageCorner(rig, rig.findSlot("hand"));

   deletePart(project, rig.findSlot("forearm"));
   check((rig.findSlot("forearm") < 0) && (rig.findBone("forearm") < 0), "deleting a part removes it and its bone");
   check(samePoint(imageCorner(rig, rig.findSlot("hand")), handCorner), "the parts below a deleted one stay in place");
   check(rig.bones[boneOfPart(rig, "hand")].parent == boneOfPart(rig, "upperarm"), "they hang on the deleted part's parent");
   check(rig.ikConstraints.empty() && (rig.findBone("hand_target") < 0), "IK that needed the deleted part goes with it");
   const Animation& kept = project.spine.animations[0];
   check(
      kept.bones.contains(rig.findBone("hand")) && kept.attachments.contains(rig.findSlot("hand")) && hasParentsFirst(rig),
      "keys stay with their parts after a delete"
   );

   Skin armour;
   armour.name = "armour";
   armour.set(rig.findSlot("hand"), RegionAttachment{.name = "hand", .path = "hand_armour"});
   rig.skins.push_back(armour);
   moveInDrawOrder(project, rig.findSlot("hand"), 0);
   check((rig.slots[0].name == "hand") && kept.attachments.contains(0), "changing the draw order keeps keys with their part");
   check(rig.skins[0].find(0, "hand") != nullptr, "changing the draw order keeps a skin's images with their part");
   deletePart(project, 0);
   check(rig.skins[0].attachments.empty(), "deleting a part removes it from the skins too");
}

void testRigSaving()
{
   const std::filesystem::path folder = testTempRoot() / "rig";
   std::filesystem::remove_all(folder);
   Project project = Project::create(folder / "hero.kinetik.json", "hero.json");
   addArm(project, true);
   Rig& rig = project.spine.rig;
   markLimbEnd(project, boneOfPart(rig, "hand"));
   moveInDrawOrder(project, rig.findSlot("torso"), 3);
   const std::string otherHand = project.addImage("hand", filledImage(30, 30, {0, 0, 255, 255}));
   check(otherHand == "hand_2", "a different picture with a part's name gets a numbered name");
   check(project.addImage("hand", filledImage(30, 30, {200, 80, 60, 255})) == "hand", "the same picture again keeps its name");
   check(project.save(), "a character built from nothing saves");
   check(std::filesystem::exists(folder / "hero_images" / "hand.png"), "its part images are written next to it");

   const auto opened = Project::open(folder / "hero.kinetik.json");
   check(opened.has_value(), "the saved character opens again");
   if (!opened)
   {
      return;
   }
   const Rig& after = opened->spine.rig;
   bool sameStructure = (rig.bones.size() == after.bones.size()) && (rig.slots.size() == after.slots.size()) &&
                        (after.ikConstraints.size() == 1) && (after.ikConstraints[0].bones == rig.ikConstraints[0].bones);
   for (size_t i = 0; sameStructure && (i < rig.bones.size()); ++i)
   {
      sameStructure = (rig.bones[i].name == after.bones[i].name) && (rig.bones[i].parent == after.bones[i].parent);
   }
   for (size_t i = 0; sameStructure && (i < rig.slots.size()); ++i)
   {
      sameStructure = (rig.slots[i].name == after.slots[i].name) && (rig.slots[i].bone == after.slots[i].bone);
   }
   check(sameStructure, "bones, parents, draw order and IK survive a save");
   check(sameCorners(allImageCorners(rig), allImageCorners(after)), "every image is where it was after a save");
   check(opened->image("torso") != nullptr, "the parts' images load with it");

   Project moved = *opened;
   moved.moveTo(folder / "elsewhere" / "hero.kinetik.json", "hero.json");
   check(
      moved.save() && std::filesystem::exists(folder / "elsewhere" / "hero_images" / "torso.png"),
      "a character saved somewhere else takes its images along"
   );
   std::ofstream(folder / "hero.psd") << "layers";
   Project linked = *opened;
   linked.settings.layerSource.file = "hero.psd";
   linked.moveTo(folder / "elsewhere" / "hero.kinetik.json", "hero.json");
   check(
      std::filesystem::equivalent(linked.resolve(linked.settings.layerSource.file), folder / "hero.psd"),
      "a character saved somewhere else still finds its layered file"
   );

   std::filesystem::create_directories(folder / "game");
   savePng(filledImage(8, 8, {0, 255, 0, 255}), folder / "game" / "sheet.png");
   std::ofstream(folder / "game" / "animations.json") << "{}";
   Project referenced = *opened;
   referenced.settings.reference.sheet = "game/sheet.png";
   referenced.settings.reference.animations = "game/animations.json";
   referenced.moveTo(folder / "far" / "away" / "hero.kinetik.json", "hero.json");
   check(
      std::filesystem::equivalent(referenced.resolve(referenced.settings.reference.sheet), folder / "game" / "sheet.png") &&
         std::filesystem::equivalent(referenced.resolve(referenced.settings.reference.animations), folder / "game" / "animations.json") &&
         !std::filesystem::path(referenced.settings.reference.sheet).is_absolute(),
      "a character saved somewhere else still finds its reference sheet, through a relative path"
   );

   Project nested = *opened;
   const std::string nestedImage = nested.addImage("arms/left", filledImage(6, 6, {255, 255, 0, 255}));
   nested.moveTo(folder / "nested" / "hero.kinetik.json", "hero.json");
   check(
      nested.save() && std::filesystem::exists(folder / "nested" / "hero_images" / (nestedImage + ".png")),
      "images in subfolders are saved along when the character is saved somewhere else"
   );
}

void testMixSetups()
{
   std::vector<Animation> animations = makeMixerAnimations();
   constexpr int idle = 0;
   constexpr int run = 1;
   constexpr int punch = 2;
   const MixSetup idleThenRun{"", {{{{idle, 0.2}, {run, 0.3}}, 1.0}}, 1.0};
   const MixSetup runAndPunch{"", {{{{run, 0.2}}, 1.0}, {{{punch, 0.2}}, 0.5}}, 1.5};
   check(mixLabel(idleThenRun, animations) == "idle > run", "a mix without a name is named after its animations in turn");
   check(mixLabel(runAndPunch, animations) == "run + punch", "tracks on top of each other join with a plus");
   check(mixLabel({"attack", {}, 1.0}, animations) == "attack", "a mix's own name wins");
   check(near(mixSeconds(animations, runAndPunch.tracks), 1.0), "a mix lasts as long as its longest track");

   const std::vector<MixSetup> mixes{idleThenRun, runAndPunch};
   const auto json = mixSetupsToJson(mixes, animations);
   std::ranges::reverse(animations);  // the Spine file's animations in another order
   const std::vector<MixSetup> loaded = mixSetupsFromJson(json, animations);
   const auto nameOf = [&animations](const MixSetup& mix, size_t track, size_t step)
   { return animations[mix.tracks[track].steps[step].animation].name; };
   check(
      (loaded.size() == 2) && (nameOf(loaded[0], 0, 0) == "idle") && (nameOf(loaded[0], 0, 1) == "run") &&
         (nameOf(loaded[1], 1, 0) == "punch"),
      "saved mixes find their animations by name"
   );
   check(
      near(loaded[0].tracks[0].steps[1].mixSeconds, 0.3) && near(loaded[1].tracks[1].alpha, 0.5) && near(loaded[1].speed, 1.5),
      "crossfades, track strengths and speed survive a save"
   );
   animations.erase(animations.begin());  // "punch", now first
   const std::vector<MixSetup> withoutPunch = mixSetupsFromJson(json, animations);
   check(withoutPunch[1].tracks.size() == 1, "a track whose animation is gone is left out on loading");

   std::vector<MixSetup> edited = mixes;
   forgetAnimation(edited, idle);
   check(
      (edited[0].tracks[0].steps.size() == 1) && (edited[0].tracks[0].steps[0].animation == run - 1),
      "deleting an animation takes it out of the mixes and moves later animations up"
   );
}

// The example character copied to a temporary folder, so saving does not touch the original.
std::filesystem::path copyExampleProject()
{
   const std::filesystem::path example(EXAMPLE_PROJECT_FILE);
   const std::filesystem::path folder = testTempRoot() / "mix_preview_test";
   std::filesystem::remove_all(folder);
   std::filesystem::copy(example.parent_path().parent_path(), folder, std::filesystem::copy_options::recursive);
   return folder / example.parent_path().filename() / example.filename();
}

int animationIndex(const Project& project, const std::string& name)
{
   const auto& animations = project.spine.animations;
   return static_cast<int>(std::ranges::find(animations, name, &Animation::name) - animations.begin());
}

void testMixProject()
{
   const std::filesystem::path file = copyExampleProject();
   auto project = Project::open(file);
   check(project.has_value(), "the example opens for mixing");
   if (!project)
   {
      return;
   }
   const int idle = animationIndex(*project, "idle");
   const int walk = animationIndex(*project, "walk");
   const int throwing = animationIndex(*project, "throw");
   const MixSetup idleThenWalk{"", {{{{idle, 0.2}, {walk, 0.2}}, 1.0}}, 1.0};
   project->mixSetups = {idleThenWalk, {"walk and throw", {{{{walk, 0.2}}, 1.0}, {{{throwing, 0.1}}, 0.8}}, 2.0}};
   check(project->save(), "the project saves");
   const auto reopened = Project::open(file);
   check(
      reopened.has_value() && (reopened->mixSetups.size() == 2) && (reopened->mixSetups[1].name == "walk and throw") &&
         (reopened->mixSetups[1].tracks.size() == 2) && (reopened->mixSetups[1].tracks[1].steps[0].animation == throwing) &&
         near(reopened->mixSetups[1].speed, 2.0),
      "mixes are saved in the project and come back on opening it"
   );

   // Without the scarf's sway: a loop alone starts already swinging, a mix starts at rest.
   project->spine.rig.physicsConstraints.clear();
   const SpriteFrames mixed = renderMixSprites(*project, idleThenWalk, defaultSkin, false);
   const double stepMs = project->spine.animations[walk].frameMilliseconds;  // the shorter of the two
   const double mixMs = mixSeconds(project->spine.animations, idleThenWalk.tracks) * millisecondsPerSecond;
   check(mixed.frames.size() == static_cast<size_t>(std::ceil(mixMs / stepMs)), "a mix GIF has one frame per step of its faster animation");
   const SpriteFrames idleAlone = renderAnimationSprites(*project, project->spine.animations[idle], defaultSkin, false);
   const SpriteFrames walkAlone = renderAnimationSprites(*project, project->spine.animations[walk], defaultSkin, false);
   check(mixed.frames.front().pixels == idleAlone.frames.front().pixels, "a mix GIF starts like its first animation");
   // Halfway through the crossfade from idle into walk.
   const double crossfadeMs = project->spine.animations[idle].frameMilliseconds * project->spine.animations[idle].frameCount + 100.0;
   const Image& blended = mixed.frames.at(static_cast<size_t>(std::ceil(crossfadeMs / stepMs)));
   const auto isAmong = [&blended](const SpriteFrames& sprites)
   { return std::ranges::any_of(sprites.frames, [&blended](const Image& frame) { return frame.pixels == blended.pixels; }); };
   check(!isAmong(idleAlone) && !isAmong(walkAlone), "a frame in the crossfade differs from every frame of both animations alone");

   MixSetup fast = idleThenWalk;
   fast.speed = 2.0;
   const SpriteFrames sped = renderMixSprites(*project, fast, defaultSkin, false);
   check(
      (sped.frames.size() == mixed.frames.size()) && (std::abs((sped.durationsMs.front() * 2) - mixed.durationsMs.front()) <= 1),
      "a faster mix shows the same frames for a shorter time"
   );

   const ExportReport report = exportMixGifs(*project, {&project->mixSetups[0]}, defaultSkin);
   check(
      report.errors.empty() && (report.written.size() == 1) && std::filesystem::exists(report.written[0]) &&
         (report.written[0].filename() == "mix_idle_walk.gif"),
      "a mix GIF is written, named after the mix"
   );
}

// A drawing whose pixels stop `margin` short of the layer's edges, as layers usually are.
Image imageWithMargin(int width, int height, int margin, Rgba color)
{
   Image image(width, height);
   for (int y = margin; y < height - margin; ++y)
   {
      for (int x = margin; x < width - margin; ++x)
      {
         image.at(x, y) = color;
      }
   }
   return image;
}

const DrawnLayer* findLayer(const LayeredImage& drawing, const std::string& name)
{
   const auto it = std::ranges::find(drawing.layers, name, &DrawnLayer::name);
   return (it == drawing.layers.end()) ? nullptr : &*it;
}

bool isAt(const DrawnLayer* layer, int left, int top, int width, int height)
{
   return (layer != nullptr) && (layer->left == left) && (layer->top == top) && (layer->image.width == width) &&
          (layer->image.height == height);
}

std::vector<std::string> layerNames(const LayeredImage& drawing)
{
   std::vector<std::string> names;
   for (const DrawnLayer& layer : drawing.layers)
   {
      names.push_back(layer.name);
   }
   return names;
}

// Examples are found by their folders, opened as pictures and copied whole.
void testExamples()
{
   const auto shipped = emptyTestFolder("examples_shipped");
   const std::filesystem::path ninja = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(ninja, shipped / "hero", std::filesystem::copy_options::recursive);
   std::filesystem::create_directories(shipped / "notes");
   std::ofstream(shipped / "notes" / "readme.txt") << "not an example";
   std::filesystem::create_directories(shipped / "blob");
   std::ofstream(shipped / "blob" / "blob.kinetik.json") << "{}";
   savePng(filledImage(4, 4, {255, 0, 0, 255}), shipped / "blob" / "preview.png");

   const std::vector<Example> examples = findExamples({shipped, shipped / "missing"});
   check(examples.size() == 2, "every folder with a project file is an example, other folders are not");
   if (examples.size() != 2)
   {
      return;
   }
   const Example& blob = examples[0];
   const Example& hero = examples[1];
   check((blob.name == "blob") && (hero.name == "hero"), "examples are named after their folders, in order");
   check(hero.projectFile == shipped / "hero" / "spine" / "ninja.kinetik.json", "the project file is found below the example's folder");
   check((blob.preview == shipped / "blob" / "preview.png") && hero.preview.empty(), "a preview.png is found when there is one");
   check(exampleThumbnail(blob, 64).width == 4, "an example with a preview.png shows it");
   const Image drawn = exampleThumbnail(hero, 64);
   check(
      (drawn.width == 64) && std::ranges::any_of(drawn.pixels, [](const Rgba& pixel) { return pixel.a == 255; }),
      "an example without a preview shows its character, drawn to fit"
   );

   const auto copies = emptyTestFolder("examples_copies");
   const auto copied = copyExample(hero, copies / "mine");
   check(
      copied && std::filesystem::exists(*copied) && (*copied == copies / "mine" / "spine" / "ninja.kinetik.json"), "a copy has all files"
   );
   check(!copyExample(hero, copies / "mine"), "a copy never goes into a folder that holds files");
}

// The ninja's fists stay clear of the head in every frame of every animation: a front
// fist there is pressed into the face, a back one is hidden behind the head.
void testExampleHandsClearOfHead()
{
   const auto example = Project::open(EXAMPLE_PROJECT_FILE);
   check(example.has_value(), "the ninja opens");
   if (!example)
   {
      return;
   }
   const Rig& rig = example->spine.rig;
   const int head = rig.findBone("head");
   const int forearms[] = {rig.findBone("forearm_front"), rig.findBone("forearm_back")};
   check((head >= 0) && (forearms[0] >= 0) && (forearms[1] >= 0), "the ninja has a head and two forearms");
   if ((head < 0) || (forearms[0] < 0) || (forearms[1] < 0))
   {
      return;
   }
   // The middle of the face in the head bone's space, and how close a fist may come to it.
   constexpr Vec2 faceCentre{100, 0};
   constexpr double closest = 170;
   std::string touching;
   for (const Animation& animation : example->spine.animations)
   {
      double nearest = 1e9;
      for (const Pose& pose : framePoses(rig, animation))
      {
         const WorldPose world = solveWorld(rig, pose);
         const Vec2 face = world.bones[head].apply(faceCentre);
         for (const int forearm : forearms)
         {
            // The fist sits just past the wrist, at the forearm's tip.
            const Vec2 fist = world.tip(forearm, rig.bones[forearm].length + 20);
            nearest = std::min(nearest, lengthOf(fist - face));
         }
      }
      if (nearest < closest)
      {
         touching += " " + animation.name;
      }
   }
   check(touching.empty(), "the ninja's fists stay clear of the head" + (touching.empty() ? std::string() : " (not in" + touching + ")"));
}

// A project folder goes into a zip and comes out the same; zips made by other tools open too.
void testZipArchives()
{
   const auto unpacked = emptyTestFolder("zip_unpacked");
   const std::filesystem::path ninja = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::vector<std::filesystem::path> files;
   for (const auto& entry : std::filesystem::recursive_directory_iterator(ninja))
   {
      if (entry.is_regular_file())
      {
         files.push_back(entry.path());
      }
   }
   const auto zip = testTempRoot() / "ninja.zip";
   check(writeZip(zip, ninja, files).has_value(), "a project folder can be zipped");
   const auto extracted = extractZip(zip, unpacked);
   const auto contents = [](const std::filesystem::path& file)
   {
      std::ifstream in(file, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(in), {});
   };
   check(
      extracted && (extracted->size() == files.size()) &&
         (contents(unpacked / "spine" / "ninja.kinetik.json") == contents(EXAMPLE_PROJECT_FILE)),
      "a zipped project folder unpacks with all its files and folders"
   );
   check(Project::open(unpacked / "spine" / "ninja.kinetik.json").has_value(), "an unpacked project opens");

   // made by Python's zipfile: art/hello.txt compressed, and an entry that points outside
   const std::vector<unsigned char> deflated{
      0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x21, 0x00, 0xe3, 0x51, 0x3d, 0x8d, 0x0a, 0x00, 0x00, 0x00,
      0x17, 0x00, 0x00, 0x00, 0x0d, 0x00, 0x00, 0x00, 0x61, 0x72, 0x74, 0x2f, 0x68, 0x65, 0x6c, 0x6c, 0x6f, 0x2e, 0x74, 0x78, 0x74, 0xcb,
      0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0x01, 0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x21,
      0x00, 0x1f, 0x28, 0xaa, 0x67, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00, 0x2e, 0x2e, 0x2f, 0x6f, 0x75,
      0x74, 0x73, 0x69, 0x64, 0x65, 0x2e, 0x74, 0x78, 0x74, 0xcb, 0xcb, 0x07, 0x00, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00,
      0x00, 0x08, 0x00, 0x00, 0x00, 0x21, 0x00, 0xe3, 0x51, 0x3d, 0x8d, 0x0a, 0x00, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00, 0x0d, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x61, 0x72, 0x74, 0x2f, 0x68, 0x65, 0x6c,
      0x6c, 0x6f, 0x2e, 0x74, 0x78, 0x74, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x21, 0x00,
      0x1f, 0x28, 0xaa, 0x67, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x80, 0x01, 0x35, 0x00, 0x00, 0x00, 0x2e, 0x2e, 0x2f, 0x6f, 0x75, 0x74, 0x73, 0x69, 0x64, 0x65, 0x2e, 0x74, 0x78, 0x74,
      0x50, 0x4b, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x77, 0x00, 0x00, 0x00, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00,
   };
   const auto other = testTempRoot() / "other.zip";
   std::ofstream(other, std::ios::binary)
      .write(reinterpret_cast<const char*>(deflated.data()), static_cast<std::streamsize>(deflated.size()));
   const auto otherFolder = emptyTestFolder("zip_other");
   const auto fromOther = extractZip(other, otherFolder);
   check(
      fromOther && (fromOther->size() == 1) && (contents(otherFolder / "art" / "hello.txt") == "hello hello hello hello"),
      "compressed zip entries unpack, and entries that point outside the folder are left out"
   );
   check(!extractZip(EXAMPLE_PROJECT_FILE, otherFolder), "a file that is no zip is refused");
}

#ifndef __EMSCRIPTEN__  // a browser page cannot start programs
// A project in a folder and file named in Greek and Japanese opens from the command line. Windows
// hands such arguments over in the system's code page unless the program runs in UTF-8.
void testCommandLineFileNames()
{
   const std::filesystem::path folder = emptyTestFolder("command_line") / u8"Ελληνικά 日本語";
   const std::filesystem::path ninja = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path();
   std::filesystem::copy(ninja, folder, std::filesystem::copy_options::recursive);
   const std::filesystem::path project = folder / "spine" / u8"プレイヤー.kinetik.json";
   std::filesystem::rename(folder / "spine" / std::filesystem::path(EXAMPLE_PROJECT_FILE).filename(), project);
   const std::string animation = Project::open(project)->spine.animations.front().name;
   const std::filesystem::path sprite = folder / u8"σκίτσο.png";
   readAll(
      quoted(KINETIK_CLI_FILE) + commandText(" frame ") + quoted(project) + commandText((" " + animation + " 0 ").c_str()) + quoted(sprite)
   );
   check(loadPng(sprite).has_value(), "kinetik_cli opens a project named in Greek and Japanese and writes a frame next to it");
}
#endif

void testPhotoshopLayers()
{
   const Rgba red{200, 0, 0, 255};
   const Rgba blue{0, 0, 200, 255};
   FixtureLayer crown{"crown", filledImage(10, 10, blue), 45, 0};
   crown.opacity = 128;
   const std::vector<FixtureLayer> layers{
      {.name = "body", .image = filledImage(20, 30, red), .left = 40, .top = 40, .isCompressed = false},
      {.name = "arm", .image = imageWithMargin(10, 30, 2, red), .left = 20, .top = 30},
      {.name = "arm", .image = imageWithMargin(10, 30, 2, red), .left = 70, .top = 30},
      {.name = "ghost", .image = filledImage(5, 5, red), .left = 0, .top = 0, .isVisible = false},
      {.name = "brim", .image = filledImage(30, 4, blue), .left = 35, .top = 10},
      crown,
   };
   const std::vector<FixtureGroup> groups{{"left", 1, 1}, {"right", 2, 2}, {"hat [merge]", 4, 5}};
   const auto path = testTempRoot() / "layers.psd";
   writeFile(path, photoshopFile(100, 80, layers, groups));

   const auto drawing = loadLayeredFile(path);
   check(drawing.has_value(), "a layered Photoshop file can be read");
   if (!drawing)
   {
      return;
   }
   check((drawing->width == 100) && (drawing->height == 80), "the drawing keeps its canvas size");
   check(
      layerNames(*drawing) == std::vector<std::string>{"body", "left_arm", "right_arm", "hat"},
      "visible layers become parts back to front; equal names take their group's name; hidden layers are left out"
   );
   check(isAt(findLayer(*drawing, "body"), 40, 40, 20, 30), "a raw layer keeps its place on the canvas");
   check(isAt(findLayer(*drawing, "left_arm"), 22, 32, 6, 26), "a compressed layer is cropped to its drawn pixels, in place");
   const DrawnLayer* hat = findLayer(*drawing, "hat");
   check(isAt(hat, 35, 0, 30, 14), "a group tagged [merge] becomes one part around all its layers");
   check(
      (hat != nullptr) && near(hat->image.at(15, 5).a, 128, 1) && (hat->image.at(15, 12).a == 255), "layer opacity carries into the part"
   );
}

void testAsepriteLayers()
{
   const Rgba green{0, 180, 0, 255};
   const std::vector<FixtureLayer> layers{
      {.name = "legs", .image = filledImage(16, 12, green), .left = 8, .top = 20, .isCompressed = false},
      {.name = "upper", .isGroup = true},
      {.name = "torso", .image = imageWithMargin(14, 14, 1, green), .left = 9, .top = 7, .groupLevel = 1},
      {.name = "sword", .image = filledImage(4, 4, green), .left = 0, .top = 0, .isVisible = false},
   };
   const auto path = testTempRoot() / "layers.aseprite";
   writeFile(path, asepriteFile(32, 32, layers));

   const auto drawing = loadLayeredFile(path);
   check(drawing.has_value(), "a layered Aseprite file can be read");
   if (!drawing)
   {
      return;
   }
   check(layerNames(*drawing) == std::vector<std::string>{"legs", "torso"}, "Aseprite layers in groups become parts; hidden ones do not");
   check(isAt(findLayer(*drawing, "legs"), 8, 20, 16, 12), "a raw Aseprite cel keeps its place");
   check(isAt(findLayer(*drawing, "torso"), 10, 8, 12, 12), "a compressed Aseprite cel is unpacked and cropped in place");
   check(drawing->isPixelArt, "Aseprite drawings count as pixel art");
}

// Where a part's image centre is in the setup pose (rig space).
Vec2 partCentre(const Project& project, const std::string& slotName)
{
   const Rig& rig = project.spine.rig;
   const int slot = rig.findSlot(slotName);
   const RegionAttachment& part = rig.slots[slot].attachments.front();
   return solveWorld(rig, setupPose(rig)).bones[rig.slots[slot].bone].apply(part.position);
}

std::vector<std::string> slotNames(const Rig& rig)
{
   std::vector<std::string> names;
   for (const SlotData& slot : rig.slots)
   {
      names.push_back(slot.name);
   }
   return names;
}

DrawnLayer drawnLayer(const std::string& name, int left, int top, int width, int height)
{
   return {name, filledImage(width, height, {90, 60, 30, 255}), left, top};
}

void testLayerImport()
{
   const auto folder = testTempRoot() / "import";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   Project project = Project::create(folder / "hero.kinetik.json", "hero.json");

   LayeredImage drawing;
   drawing.width = 100;
   drawing.height = 100;
   drawing.layers = {drawnLayer("body", 40, 40, 20, 40), drawnLayer("head", 35, 20, 30, 20)};
   const LayerImportSummary first = importLayers(project, drawing, "hero.psd");
   const Rig& rig = project.spine.rig;
   check((first.added == 2) && (rig.bones.size() == 3) && (rig.bones[0].name == "root"), "each layer gets a bone on a new root");
   check(slotNames(rig) == std::vector<std::string>{"body", "head"}, "parts keep the drawing's order");
   const Vec2 body = partCentre(project, "body");
   const Vec2 head = partCentre(project, "head");
   check(
      near(body.x, 0) && near(body.y, 40) && near(head.x, 0) && near(head.y, 70),
      "parts sit where they were drawn, the root at the bottom middle"
   );
   check(near(rig.bones[1].position.y, 60) && near(rig.bones[1].length, 40), "a tall part hangs from its top edge");
   check(near(rig.bones[2].position.y, 70), "a wide part turns around its centre");
   check((project.image("head") != nullptr) && (project.image("head")->width == 30), "the parts' images are in the project");

   // The artist rigs and animates, then redraws the head taller at the top and adds a neck.
   project.spine.rig.bones[2].position.x += 5;
   Animation blink;
   blink.name = "blink";
   blink.attachments[1] = {{0, AttachmentName("head"), {}}};
   project.spine.animations.push_back(blink);
   Skin helmet{"helmet", {}};
   helmet.set(1, {.name = "head", .path = "head_helmet", .width = 30, .height = 20});
   project.spine.rig.skins.push_back(helmet);
   drawing.layers = {drawnLayer("body", 40, 40, 20, 40), drawnLayer("neck", 45, 36, 10, 6), drawnLayer("head", 35, 16, 30, 24)};
   const LayerImportSummary second = importLayers(project, drawing, "hero.psd");
   check((second.added == 1) && (second.updated == 1), "importing again adds new layers and updates changed ones only");
   check(slotNames(rig) == std::vector<std::string>{"body", "neck", "head"}, "a new layer lands at its depth in the drawing");
   check(rig.bones.size() == 4, "updating a part keeps its bone");
   const Vec2 redrawn = partCentre(project, "head");
   check(near(redrawn.x, 5) && near(redrawn.y, 72), "a redrawn part moves as far as its layer, and keeps the rig's changes");
   check(project.image("head")->height == 24, "a redrawn part gets its new image");
   check(project.spine.animations[0].attachments.contains(2), "keys follow their part when a part is inserted below it");
   check(rig.skins[0].find(2, "head") != nullptr, "skins follow their part when a part is inserted below it");

   check(project.save(), "an imported project saves");
   const auto reopened = Project::open(folder / "hero.kinetik.json");
   check(reopened.has_value(), "a saved import opens again");
   if (!reopened)
   {
      return;
   }
   check(slotNames(reopened->spine.rig) == slotNames(rig), "the parts survive saving");
   check((reopened->image("neck") != nullptr) && (reopened->image("neck")->height == 6), "part images are saved next to the skeleton");
   Project again = *reopened;
   const LayerImportSummary unchanged = importLayers(again, drawing, "hero.psd");
   check((unchanged.added == 0) && (unchanged.updated == 0), "the drawing's layout is saved: importing it again changes nothing");
}

// Photoshop files in 16 bits, CMYK or greyscale, packed with zip as Photoshop does for 16 bits.
void testPhotoshopFormats()
{
   const Rgba orange{230, 120, 10, 255};
   const Rgba halfGrey{128, 128, 128, 128};
   const std::vector<FixtureLayer> layers{
      {.name = "body", .image = filledImage(6, 5, orange), .left = 2, .top = 3},
      {.name = "shadow", .image = filledImage(4, 4, halfGrey), .left = 1, .top = 1},
   };
   const auto folder = emptyTestFolder("photoshop_formats");
   struct Case
   {
      const char* file;
      PhotoshopFormat format;
      const char* what;
   };
   using Mode = PhotoshopFormat::Mode;
   const Case cases[] = {
      {"rgb16.psd", {.depth = 16}, "a 16-bit Photoshop file imports, its colours rounded to 8 bits"},
      {"rgb16_zip.psd", {.depth = 16, .isZipped = true}, "zip-packed 16-bit layers are unpacked"},
      {"rgb16_predicted.psd",
       {.depth = 16, .isZipped = true, .isPredicted = true},
       "zip with prediction (Photoshop's 16-bit default) is undone"},
      {"rgb8_predicted.psd", {.isZipped = true, .isPredicted = true}, "zip with prediction works in 8 bits too"},
      {"cmyk.psd", {.mode = Mode::Cmyk}, "a CMYK Photoshop file imports in RGB"},
      {"cmyk16.psd", {.mode = Mode::Cmyk, .depth = 16, .isZipped = true, .isPredicted = true}, "a 16-bit CMYK file imports"},
   };
   for (const Case& c : cases)
   {
      writeFile(folder / c.file, photoshopFile(10, 10, layers, {}, c.format));
      const auto drawing = loadLayeredFile(folder / c.file);
      const DrawnLayer* body = drawing ? findLayer(*drawing, "body") : nullptr;
      const DrawnLayer* shadow = drawing ? findLayer(*drawing, "shadow") : nullptr;
      const bool isRight =
         isAt(body, 2, 3, 6, 5) && (body->image.at(3, 2) == orange) && (shadow != nullptr) && (shadow->image.at(0, 0) == halfGrey);
      check(isRight, std::string(c.what) + (drawing ? "" : ": " + drawing.error()));
   }
   writeFile(folder / "grey.psd", photoshopFile(10, 10, layers, {}, {.mode = Mode::Grayscale}));
   const auto grey = loadLayeredFile(folder / "grey.psd");
   const DrawnLayer* greyBody = grey ? findLayer(*grey, "body") : nullptr;
   check((greyBody != nullptr) && (greyBody->image.at(0, 0) == Rgba{230, 230, 230, 255}), "a greyscale Photoshop file imports in grey");
}

// An animated Aseprite file: each different look of a layer in a later frame becomes a frame
// image of that part, which the import adds to the part's slot.
void testAsepriteFrames()
{
   const Rgba skin{240, 200, 160, 255};
   const Rgba red{200, 0, 0, 255};
   const std::vector<FixtureLayer> layers{
      {.name = "head", .image = filledImage(10, 10, skin), .left = 5, .top = 5},
      {.name = "mouth", .image = filledImage(4, 1, red), .left = 8, .top = 11},
   };
   const std::vector<FixtureCel> later{
      {.frame = 1, .layer = 0, .isLinked = true},
      {.frame = 1, .layer = 1, .image = filledImage(4, 3, red), .left = 8, .top = 9},
      {.frame = 2, .layer = 0, .isLinked = true},
      {.frame = 2, .layer = 1, .image = filledImage(4, 1, red), .left = 8, .top = 11},
      {.frame = 3, .layer = 0, .isLinked = true},
      {.frame = 3, .layer = 1, .image = filledImage(4, 3, red), .left = 8, .top = 9},
   };
   const auto folder = emptyTestFolder("aseprite_frames");
   writeFile(folder / "face.aseprite", asepriteFile(20, 20, layers, later));
   const auto drawing = loadLayeredFile(folder / "face.aseprite");
   check(drawing.has_value(), "an animated Aseprite file can be read");
   if (!drawing)
   {
      return;
   }
   check(
      layerNames(*drawing) == std::vector<std::string>{"head", "mouth", "mouth_2"},
      "a layer that looks different in a later frame gets one frame image per different look; linked and repeated cels add none"
   );
   const DrawnLayer* open = findLayer(*drawing, "mouth_2");
   check(isAt(open, 8, 9, 4, 3) && (open->frameOf == "mouth"), "a frame image keeps its place and knows its part");

   Project project = Project::create(folder / "face.kinetik.json", "face.json");
   const LayerImportSummary summary = importLayers(project, *drawing, "face.aseprite");
   const Rig& rig = project.spine.rig;
   check((summary.added == 2) && (summary.frames == 1), "the import counts parts and frame images apart");
   check(slotNames(rig) == std::vector<std::string>{"head", "mouth"}, "a frame image is no part of its own");
   const int mouth = rig.findSlot("mouth");
   const auto& images = rig.slots[mouth].attachments;
   check(
      (images.size() == 2) && (images[1].name == "mouth_2") && (project.image("mouth_2") != nullptr),
      "the frame image joins its part's slot"
   );
   if (images.size() == 2)
   {
      const WorldPose world = solveWorld(rig, setupPose(rig));
      const Vec2 closed = world.bones[rig.slots[mouth].bone].apply(images[0].position);
      const Vec2 opened = world.bones[rig.slots[mouth].bone].apply(images[1].position);
      check(near(opened.x, closed.x) && near(opened.y, closed.y + 1), "the frame image sits where it was drawn");
   }
   const LayerImportSummary again = importLayers(project, *drawing, "face.aseprite");
   check((again.added == 0) && (again.updated == 0) && (again.frames == 0), "importing the same animation again changes nothing");
}

// Pictures in folders named in any script: on Windows a narrow file name cannot hold every letter.
void testPicturesInFoldersWithAnyLetters()
{
   Image picture(2, 2);
   picture.at(1, 1) = {10, 20, 30, 255};
   const std::filesystem::path file =
      emptyTestFolder("any_letters") / std::filesystem::path(u8"\u65e5\u672c \u0395\u03bb\u03bb\u03ac\u03b4\u03b1") / "part.png";
   check(savePng(picture, file), "a PNG is saved in a folder named in Japanese and Greek");
   const std::optional<Image> loaded = loadPng(file);
   check(loaded && (loaded->pixels == picture.pixels), "the PNG loads back from that folder");
}

// The window icon: PNG bytes decoded from memory, then shrunk to the smaller icon sizes.
void testIconImages()
{
   Image source(4, 2);
   source.at(0, 0) = {200, 100, 50, 255};
   source.at(1, 0) = {0, 0, 0, 0};
   source.at(2, 0) = {0, 0, 255, 255};
   source.at(3, 0) = {255, 0, 0, 255};
   const auto file = emptyTestFolder("icon_images") / "icon.png";
   savePng(source, file);
   std::ifstream stream(file, std::ios::binary);
   const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
   const auto decoded = decodeImage(bytes.data(), bytes.size());
   check(decoded && (decoded->pixels == source.pixels), "PNG bytes in memory decode to the saved pixels");
   check(!decodeImage(bytes.data(), bytes.size() / 2), "cut-off PNG bytes are refused");

   const Image half = scaledDownAveraged(source, 2);
   check((half.width == 2) && (half.height == 1), "shrinking by two halves both sides");
   check(half.at(0, 0) == Rgba{200, 100, 50, 63}, "transparent pixels fade the edge without darkening it");
   check(half.at(1, 0) == Rgba{127, 0, 127, 127}, "opaque pixels average their colours");
}

// The mix preview of a pixel art character shows the part of the cell the figure covers.
void testFigureInCell()
{
   Project project;
   project.settings.pixel.scale = 16;
   const CellLayout cell{72, 48, {36, 48}};
   // Art 160 wide and 320 tall, standing on the root: 10 by 20 sprite pixels above the origin.
   SmoothFraming figure;
   figure.view.d = -1;
   figure.view.tx = 80;
   figure.view.ty = 320;
   figure.width = 160;
   figure.height = 320;
   check(figureInCell(project, figure, cell) == CellArea{30, 27, 12, 21}, "the preview shows the figure and a pixel around it");
   figure.view.tx = 1000;
   figure.width = 2000;
   check(figureInCell(project, figure, cell) == CellArea{0, 27, 72, 21}, "a figure wider than the cell shows the cell's width");
}

int main(int argc, char** argv)
{
   testIk();
   testPlainSpineFitsCell();
   testFigureInCell();
   testIkOptions();
   testIkUnderSquashedThigh();
   testIkBelowSquashingHip();
   testNoScale();
   testPoseTool();
   testCurves();
   testStaleFrames();
   testSpineBezierEvaluation();
   testCurveGraph();
   testCurveBumps();
   testSeparateAxes();
   testShearCurves();
   testMixer();
   testMixSetups();
   testMixProject();
   testSpineRoundTrip();
   testSpineAxisCurves();
   testSpineIkRoundTrip();
   testShrink();
   testCycleTools();
   testMirrorIk();
   testMirrorFromAStride();
   testMovedRootKeepsKnees();
   testKeyEdits();
   testEngineExport();
   testRigParts();
   testMovingTheRoot();
   testRigParents();
   testRigBonesFollowPictures();
   testRigLimbs();
   testRigDeleting();
   testRigSaving();
   testSkinResolution();
   testSkinRoundTrip();
   testSkinExport();
   testExporterRegistry();
   testPicturesInFoldersWithAnyLetters();
   testIconImages();
   testPhotoshopLayers();
   testAsepriteLayers();
   testPhotoshopFormats();
   testAsepriteFrames();
   testLayerImport();
   testExamples();
   testExampleHandsClearOfHead();
   testZipArchives();
#ifndef __EMSCRIPTEN__
   testCommandLineFileNames();
#endif
   testSlotKeys(check);
   testBoneTransforms(check);
   testMeshes(check);
   testPaths(check);
   testSequences(check);
   testSounds(check);
   testTransformConstraints(check);
   testSliders(check);
   testClipping(check);
   testPhysics(check);
   testSpineBinary(check);
   testMotionPath(check);
   testSmoothOutput(check);
   testWebPage(check);
   testParallel(check);
   testRetarget(check);
   testAutoRig(check);
   testFingerTracking(check);
#ifndef __EMSCRIPTEN__  // a browser page has no network sockets
   testLiveLink(check);
#endif
   testActOut(check);
   testPlugins(check);
#ifdef KINETIK_HAS_EDITOR
   testEditor(check);
   testGuides(check);
   testAgents(check);
#endif
   const MotionTestCounts motion = runMotionTests();
   checks += motion.checks;
   failures += motion.failures;
   for (int i = 1; i < argc; ++i)
   {
      if (std::filesystem::is_regular_file(argv[i]))
      {
         testProject(argv[i]);
      }
   }
   std::printf("%d checks, %d failed\n", checks, failures);
   std::error_code ignored;  // a file a test left open must not fail the run
   std::filesystem::remove_all(testTempRoot(), ignored);
   return (failures == 0) ? 0 : 1;
}
