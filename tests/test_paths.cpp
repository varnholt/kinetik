// Tests for paths: bones land where Spine's runtime puts them (positions, spacing, rotation
// modes, mixes, closed paths, the order with IK), paths drawn and followed in Rig mode, keys,
// path deform keys, paths in skins, and the Spine JSON round trip.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

#include "check.h"
#include "core/cycle_tools.h"
#include "core/path_attachments.h"
#include "core/path_edits.h"
#include "core/pose.h"
#include "core/rig_building.h"
#include "core/slot_edits.h"
#include "io/spine_json.h"

namespace
{
constexpr double boneLength = 50;
constexpr int chainLength = 3;
constexpr int firstLink = 1;  // the chain's bones are 1, 2 and 3; 0 is the root
constexpr double pathEnd = 300;
constexpr int curveSamples = 4000;

bool near(double a, double b, double tolerance = 1e-3)
{
   return std::abs(a - b) <= tolerance;
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = std::filesystem::temp_directory_path() / "kinetik_tests" / name;
   std::filesystem::create_directories(path.parent_path());
   std::ofstream(path) << text;
   return path;
}

PathVertex at(double x, double y)
{
   return {{x, y}, {}};
}

// A path from (0, 0) to (300, 0) whose handles sit at a third and two thirds: a straight line
// that the curve runs along at an even speed, so every distance along it is its x.
PathAttachment straightPath()
{
   PathAttachment path;
   path.name = "line";
   path.vertices = {at(-100, 0), at(0, 0), at(100, 0), at(200, 0), at(pathEnd, 0), at(400, 0)};
   return path;
}

// A quarter turn from (0, 0) to (200, 200), leaving to the right and arriving upwards.
PathAttachment curvedPath()
{
   PathAttachment path;
   path.name = "curve";
   path.vertices = {at(-100, 0), at(0, 0), at(110, 0), at(200, 90), at(200, 200), at(200, 300)};
   return path;
}

// A root, a chain of three bones hanging somewhere else, and a slot on the root showing `path`.
Rig makeChainRig(const PathAttachment& path)
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"tail1", 0, {40, 90}, 90, {1, 1}, boneLength, ""});
   rig.bones.push_back({"tail2", 1, {boneLength, 0}, 20, {1, 1}, boneLength, ""});
   rig.bones.push_back({"tail3", 2, {boneLength, 0}, 20, {1, 1}, boneLength, ""});
   SlotData slot;
   slot.name = "path";
   slot.bone = 0;
   slot.setupAttachment = path.name;
   slot.paths.push_back(path);
   rig.slots.push_back(slot);
   PathConstraintData constraint;
   constraint.name = "tail_follow";
   constraint.bones = {1, 2, 3};
   constraint.target = 0;
   constraint.rotateMode = PathRotateMode::Chain;
   rig.pathConstraints.push_back(constraint);
   return rig;
}

WorldPose solved(const Rig& rig)
{
   return solveWorld(rig, setupPose(rig));
}

double worldRotation(const WorldPose& world, int bone)
{
   return radiansToDegrees(std::atan2(world.bones[bone].c, world.bones[bone].a));
}

// True when the chain's bones start at these x positions on the line, all lying along it.
bool linksAt(const WorldPose& world, const std::vector<double>& xs)
{
   bool isAt = true;
   for (size_t i = 0; i < xs.size(); ++i)
   {
      const int bone = firstLink + static_cast<int>(i);
      isAt = isAt && near(world.origin(bone).x, xs[i], 1e-6) && near(world.origin(bone).y, 0, 1e-6) &&
             near(worldRotation(world, bone), 0, 1e-6);
   }
   return isAt;
}

PathConstraintData& constraintOf(Rig& rig)
{
   return rig.pathConstraints[0];
}

void testSpacingModes(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   check(linksAt(solved(rig), {0, 50, 100}), "length spacing lays the bones end to end from the path's start");

   // Chain mode joins each bone to the one before; turning along the path leaves the gaps open.
   constraintOf(rig).rotateMode = PathRotateMode::Tangent;
   constraintOf(rig).setup.spacing = 10;
   check(linksAt(solved(rig), {0, 60, 120}), "length spacing adds the gap to each bone's length");

   constraintOf(rig).spacingMode = PathSpacingMode::Fixed;
   constraintOf(rig).setup.spacing = 80;
   check(linksAt(solved(rig), {0, 80, 160}), "fixed spacing puts the bones the same distance apart");

   constraintOf(rig).spacingMode = PathSpacingMode::Percent;
   constraintOf(rig).setup.spacing = 0.25;
   check(linksAt(solved(rig), {0, 75, 150}), "percent spacing is a share of the path's length");

   constraintOf(rig).spacingMode = PathSpacingMode::Proportional;
   constraintOf(rig).rotateMode = PathRotateMode::ChainScale;
   constraintOf(rig).setup.spacing = 1;
   check(linksAt(solved(rig), {0, 100, 200}), "proportional spacing spreads the chain over the whole path");
}

void testPositionModes(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   constraintOf(rig).setup.position = 0.5;
   check(linksAt(solved(rig), {150, 200, 250}), "a percent position starts the chain halfway along the path");

   constraintOf(rig).positionMode = PathPositionMode::Fixed;
   constraintOf(rig).setup.position = 30;
   check(linksAt(solved(rig), {30, 80, 130}), "a fixed position starts the chain that far along the path");

   constraintOf(rig).setup.position = 220;
   check(linksAt(solved(rig), {220, 270, 320}), "past the end the chain carries on along the path's last direction");

   constraintOf(rig).setup.position = -40;
   check(linksAt(solved(rig), {-40, 10, 60}), "before the start it carries on backwards");
}

void testRotateModes(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   constraintOf(rig).rotateMode = PathRotateMode::ChainScale;
   constraintOf(rig).spacingMode = PathSpacingMode::Fixed;
   constraintOf(rig).setup.spacing = 80;
   const WorldPose stretched = solved(rig);
   check(
      linksAt(stretched, {0, 80, 160}) && near(std::hypot(stretched.bones[1].a, stretched.bones[1].c), 80 / boneLength, 1e-6),
      "chain scale stretches each bone to reach the next one"
   );
   const Pose baked = bakeIk(rig, setupPose(rig));
   check(near(baked.bones[1].scale.x, 80 / boneLength, 1e-6), "the stretch can be keyed as the bone's own scale");

   Rig curved = makeChainRig(curvedPath());
   constraintOf(curved).rotateMode = PathRotateMode::Tangent;
   const WorldPose world = solved(curved);
   const std::vector<Vec2> vertices = pathWorldVertices(curvedPath(), world.bones, 0);
   const PathCurve curve = pathCurves(vertices, false).at(0);
   bool isOnCurve = true;
   bool isAlongCurve = true;
   double previousDistance = 0;
   bool isSpacedByLength = true;
   for (int link = 0; link < chainLength; ++link)
   {
      const Vec2 origin = world.origin(firstLink + link);
      double best = std::numeric_limits<double>::max();
      double bestT = 0;
      for (int s = 0; s <= curveSamples; ++s)
      {
         const double t = static_cast<double>(s) / curveSamples;
         const double d = lengthOf(curve.at(t) - origin);
         if (d < best)
         {
            best = d;
            bestT = t;
         }
      }
      isOnCurve = isOnCurve && (best < 0.1);
      const Vec2 tangent = curve.at(std::min(1.0, bestT + 1e-4)) - curve.at(std::max(0.0, bestT - 1e-4));
      isAlongCurve = isAlongCurve && near(wrapDegrees(worldRotation(world, firstLink + link) - directionDegrees(tangent)), 0, 0.5);
      // The distance walked along the curve to this bone, which Spine spreads by bone length.
      double walked = 0;
      for (int s = 0; s < curveSamples; ++s)
      {
         const double t0 = static_cast<double>(s) / curveSamples;
         const double t1 = static_cast<double>(s + 1) / curveSamples;
         if (t1 > bestT)
         {
            break;
         }
         walked += lengthOf(curve.at(t1) - curve.at(t0));
      }
      isSpacedByLength = isSpacedByLength && ((link == 0) || near(walked - previousDistance, boneLength, 1.0));
      previousDistance = walked;
   }
   check(isOnCurve, "every bone of the chain lands on the curve");
   check(isAlongCurve, "tangent mode turns each bone along the curve where it sits");
   check(isSpacedByLength, "the bones sit a bone's length apart along the curve");

   constraintOf(curved).rotateMode = PathRotateMode::Chain;
   const WorldPose chained = solved(curved);
   bool isPointingOn = true;
   for (int link = 0; link + 1 < chainLength; ++link)
   {
      const Vec2 tip = chained.tip(firstLink + link, boneLength);
      isPointingOn = isPointingOn && (lengthOf(tip - chained.origin(firstLink + link + 1)) < 1e-6);
   }
   check(isPointingOn, "chain mode points each bone's tip at the next bone");
}

void testMixes(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   const WorldPose free = solveWorld(Rig{rig.bones, rig.slots}, setupPose(rig));
   constraintOf(rig).setup.mix = {0, 0.5, 0.5};
   const WorldPose half = solved(rig);
   const Vec2 expected = free.origin(1) * 0.5;
   check(
      near(half.origin(1).x, expected.x, 1e-6) && near(half.origin(1).y, expected.y, 1e-6) && near(worldRotation(half, 1), 90, 1e-6),
      "a half move mix puts the bone halfway to the path and keeps its rotation"
   );
   constraintOf(rig).setup.mix = {0, 0, 0};
   check(near(solved(rig).origin(2).x, free.origin(2).x, 1e-9), "zero mixes leave the chain alone");
}

void testClosedAndStoredLengths(const Check& check)
{
   // A closed path around a square, an even 100 on each side.
   PathAttachment loop;
   loop.name = "loop";
   loop.closed = true;
   const double third = 100.0 / 3.0;
   loop.vertices = {
      at(0, third),
      at(0, 0),
      at(third, 0),
      at(100 - third, 0),
      at(100, 0),
      at(100, third),
      at(100, 100 - third),
      at(100, 100),
      at(100 - third, 100),
      at(third, 100),
      at(0, 100),
      at(0, 100 - third)
   };
   Rig rig = makeChainRig(loop);
   constraintOf(rig).setup.position = 0.25;
   const WorldPose quarter = solved(rig);
   constraintOf(rig).setup.position = 1.25;
   const WorldPose wrapped = solved(rig);
   check(
      near(quarter.origin(1).x, 100, 1e-6) && near(quarter.origin(1).y, 0, 1e-6) && near(wrapped.origin(3).x, quarter.origin(3).x, 1e-6) &&
         near(wrapped.origin(3).y, quarter.origin(3).y, 1e-6),
      "a closed path wraps around: a quarter is the second corner, and 1.25 is a quarter again"
   );
   check(near(quarter.origin(3).x, 100, 1e-6) && near(quarter.origin(3).y, 100, 1e-6), "the chain turns the corner along the loop");

   PathAttachment stored = straightPath();
   stored.constantSpeed = false;
   stored.lengths = {pathEnd, pathEnd};
   check(linksAt(solved(makeChainRig(stored)), {0, 50, 100}), "a path with stored lengths spreads the bones by them");
}

void testOrderWithIk(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   rig.bones.push_back({"aim", 0, {100, 100}, 0, {1, 1}, 0, ""});
   rig.ikConstraints.push_back({.name = "aim_ik", .bones = {3}, .target = 4, .order = 1});
   constraintOf(rig).order = 0;
   const WorldPose ikLast = solved(rig);
   check(near(worldRotation(ikLast, 3), 90, 1e-3), "IK that runs after the path turns the last bone to its target");
   rig.ikConstraints[0].order = 2;
   constraintOf(rig).order = 3;
   check(near(worldRotation(solved(rig), 3), 0, 1e-6), "a path that runs after the IK has the last word");
   rig.ikConstraints[0].order = 3;
   check((rig.constraintSolveOrder().front() == ConstraintStep{ConstraintStep::Kind::Ik, 0}), "on equal order IK runs first, as in Spine");
}

// A body with a leg whose IK was set up first: following a path puts the path first, so the leg
// still reaches its target after the body has moved onto the path.
void testFollowRunsBeforeLegs(const Check& check)
{
   Project project;
   Rig& rig = project.spine.rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"body1", 0, {0, 0}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"body2", 1, {40, 0}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"leg", 2, {20, 0}, -90, {1, 1}, 30, ""});
   rig.bones.push_back({"foot", 0, {60, -200}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"body3", 2, {40, 0}, 0, {1, 1}, 40, ""});
   rig.ikConstraints.push_back({.name = "leg_ik", .bones = {3}, .target = 4, .order = 0});
   const std::vector<PathPointPlacement> points{{{0, -100}, {-60, -100}, {60, -100}}, {{180, -100}, {120, -100}, {240, -100}}};
   const int slot = addPath(project, 0, points, false);
   followPath(project, chainFrom(rig, 1, slot), slot);
   check(rig.pathConstraints[0].order < rig.ikConstraints[0].order, "a path runs before the IK of the legs hanging on its chain");
   const WorldPose world = solved(rig);
   check(near(world.origin(2).y, -100, 1e-6), "the body lies on the path");
   const Vec2 toFoot = world.origin(4) - world.origin(3);
   check(near(worldRotation(world, 3), directionDegrees(toFoot), 1e-3), "the leg points at its target from where the body went");
}

void testBoundPath(const Check& check)
{
   // The path's end point is carried by a bone; moving the bone bends the path the chain follows.
   PathAttachment path = straightPath();
   Rig rig = makeChainRig(path);
   rig.bones.push_back({"end", 0, {pathEnd, 0}, 0, {1, 1}, 0, ""});
   PathAttachment& bound = rig.slots[0].paths[0];
   for (int v = 3; v < 6; ++v)
   {
      const Vec2 p = bound.vertices[v].position;
      bound.vertices[v] = {{}, {{4, {p.x - pathEnd, p.y}, 1.0}}};
   }
   constraintOf(rig).setup.position = 1;
   Pose pose = setupPose(rig);
   pose.bones[4].position = {pathEnd, 120};
   check(near(solveWorld(rig, pose).origin(1).y, 120, 1e-6), "a path bound to a bone moves with it, and the chain with the path");
}

void testDrawAndFollow(const Check& check)
{
   Project project;
   Rig& rig = project.spine.rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"tail1", 0, {0, 50}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"tail2", 1, {40, 0}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"tail3", 2, {40, 0}, 0, {1, 1}, 40, ""});
   project.poses.push_back({"rest", setupPose(rig)});
   const std::vector<PathPointPlacement> points{{{0, 0}, {-60, 0}, {60, 0}}, {{180, 0}, {120, 0}, {240, 0}}};
   const int slot = addPath(project, 0, points, false);
   check(
      (slot >= 0) && (rig.slots[slot].paths.size() == 1) && (rig.findBone("path_1") >= 0), "drawing a path adds it with a bone per point"
   );
   const std::vector<int> chain = chainFrom(rig, 1, slot);
   check(chain == std::vector<int>{1, 2, 3}, "the chain runs from the picked bone down its only children");
   check(chainFrom(rig, 0, slot).empty(), "a bone the path hangs on cannot follow it");
   followPath(project, chain, slot);
   const WorldPose world = solved(rig);
   check(
      near(world.origin(1).x, 0, 1e-6) && near(world.origin(2).x, 40, 1e-6) && near(world.origin(3).y, 0, 1e-6),
      "the chain lies on the drawn path"
   );
   check(project.poses[0].pose.paths.size() == 1, "saved poses get the new constraint's values");

   Animation wag;
   wag.name = "wag";
   Pose moved = setupPose(rig);
   moved.paths[0].position = 0.5;
   keyPose(rig, wag, 4, moved, KeyScope::ChangedOnly);
   check(
      wag.paths.contains(0) && near(samplePose(rig, wag, 4).paths[0].position, 0.5) && (samplePose(rig, wag, 4).paths[0].mix == PathMix{}),
      "a path position is keyed and played back"
   );
   const int endBone = rig.findBone("path_2");
   Pose bent = setupPose(rig);
   bent.bones[endBone].position = {180, 90};
   check(solveWorld(rig, bent).origin(3).y > 1, "moving a point's bone reshapes the path and the chain follows");

   movePathVertex(rig, slot, "path", defaultSkin, 2, {60, 60}, false);
   const std::vector<Vec2> vertices = pathWorldVertices(rig.slots[slot].paths[0], solved(rig).bones, 0);
   check(
      near(vertices[0].x, -60 / std::sqrt(2.0), 1e-6) && near(vertices[0].y, -60 / std::sqrt(2.0), 1e-6),
      "dragging a handle turns the opposite one with it"
   );

   project.spine.animations.push_back(wag);
   deleteBone(project, rig.findBone("tail2"));
   check((rig.pathConstraints.size() == 1) && (rig.pathConstraints[0].bones.size() == 2), "deleting a bone takes it out of the chain");
   deleteBone(project, rig.findBone("path_1"));
   check(rig.slots[slot].paths[0].vertices[1].bindings.at(0).bone == 0, "a deleted point bone hands its points to its parent");
   removeSlot(project, slot);
   check(rig.pathConstraints.empty() && project.spine.animations[0].paths.empty(), "removing the path removes the constraint and its keys");
}

// A neck with a fin on a path and a head at its end: the chain runs past the fin and ends at the
// neck, the head keeps its angle.
void testChainEnd(const Check& check)
{
   Project project;
   Rig& rig = project.spine.rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"neck1", 0, {0, 0}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"neck2", 1, {40, 0}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"head", 2, {40, 0}, -90, {1, 1}, 30, ""});
   const std::vector<PathPointPlacement> points{{{0, 0}, {0, -60}, {0, 60}}, {{0, 180}, {0, 120}, {0, 240}}};
   const int slot = addPath(project, 0, points, false);
   const int neck2 = rig.findBone("neck2");
   const int head = rig.findBone("head");
   rig.bones.push_back({"fin", 1, {20, -10}, 90, {1, 1}, 20, ""});
   const std::vector<int> chain = chainFrom(rig, rig.findBone("neck1"), slot);
   check(chain == std::vector<int>{1, neck2, head}, "a chain runs on past a bone on its side, through the child at the tip");
   followPath(project, chain, slot);
   check(canEndPathChainAt(rig, neck2), "a chain with bones below the picked one can end there");
   check(!canEndPathChainAt(rig, head) && !canEndPathChainAt(rig, 0), "the last bone of a chain, or a bone off it, cannot end it");

   endPathChainAt(rig, neck2);
   check(rig.pathConstraints[0].bones == std::vector<int>{1, neck2}, "the chain ends at the picked bone");
   const WorldPose world = solved(rig);
   check(near(world.origin(neck2).y, 40, 1e-6), "the neck still follows the path");
   const double turn = directionDegrees(world.bones[head].apply({1, 0}) - world.origin(head)) -
                       directionDegrees(world.bones[neck2].apply({1, 0}) - world.origin(neck2));
   check(near(wrapDegrees(turn), -90, 1e-6), "the head keeps its own angle to the neck");
}

void testRoundTrip(const Check& check)
{
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00"},
      "bones": [
         {"name": "root"},
         {"name": "tail1", "parent": "root", "length": 50},
         {"name": "tail2", "parent": "tail1", "x": 50, "length": 50},
         {"name": "handle", "parent": "root", "x": 300}
      ],
      "slots": [{"name": "rope", "bone": "root", "attachment": "rope"}],
      "ik": [{"name": "aim", "order": 2, "bones": ["tail2"], "target": "handle"}],
      "transform": [{"name": "keep", "order": 0, "bones": ["handle"], "target": "root"}],
      "physics": [{"name": "sway", "order": 1, "bone": "handle", "rotate": 1}],
      "path": [{"name": "rope_follow", "order": 5, "bones": ["tail1", "tail2"], "target": "rope", "spacingMode": "fixed",
                "rotateMode": "chainScale", "position": 0.1, "spacing": 60, "mixRotate": 0.5, "mixX": 0.75}],
      "skins": [{"name": "default", "attachments": {"rope": {"rope": {"type": "path", "lengths": [300, 300], "vertexCount": 6,
         "vertices": [1, 0, -100, 0, 1, 1, 0, 0, 0, 1, 1, 0, 100, 0, 1, 1, 3, -100, 0, 1, 1, 3, 0, 0, 1, 1, 3, 100, 0, 1],
         "color": "ff8819ff"}}}}],
      "animations": {"swing": {"path": {"rope_follow": {
         "position": [{"time": 0.2, "value": 0.4, "curve": [0.25, 0.45, 0.35, 0.6]}, {"time": 0.4, "value": 0.6}],
         "spacing": [{"value": 70}],
         "mix": [{"mixRotate": 1, "mixX": 0.5}, {"time": 0.4, "mixRotate": 0, "mixX": 0, "mixY": 0}]
      }}}}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("paths.json", json), {});
   check(loaded.ok && (loaded.document.rig.pathConstraints.size() == 1), "a skeleton with a path constraint loads");
   if (!loaded.ok || loaded.document.rig.pathConstraints.empty())
   {
      return;
   }
   const Rig& rig = loaded.document.rig;
   const PathConstraintData& constraint = rig.pathConstraints[0];
   check(
      (constraint.spacingMode == PathSpacingMode::Fixed) && (constraint.rotateMode == PathRotateMode::ChainScale) &&
         (constraint.positionMode == PathPositionMode::Percent) && near(constraint.setup.mix.y, 0.75),
      "path constraint modes load, and mixY falls back to mixX"
   );
   const PathAttachment* path = rig.findPath(0, "rope");
   check((path != nullptr) && (path->pointCount() == 2) && (path->vertices[4].bindings.at(0).bone == 3), "bound path vertices load");
   const std::vector<ConstraintStep> steps = rig.constraintSolveOrder();
   check(
      (steps.size() == 4) && (steps[0].kind == ConstraintStep::Kind::Transform) && (steps[1].kind == ConstraintStep::Kind::Physics) &&
         (steps[2].kind == ConstraintStep::Kind::Ik),
      "constraints run in the file's order, physics among them as in Spine"
   );
   const Animation& swing = loaded.document.animations.at(0);
   const PathTimelines& timelines = swing.paths.at(0);
   check(
      (timelines.position.size() == 3) && near(samplePose(rig, swing, 0).paths[0].position, 0.1) &&
         near(samplePose(rig, swing, 12).paths[0].position, 0.6),
      "before its first key a path timeline holds the setup value"
   );
   check(near(samplePose(rig, swing, 0).paths[0].mix.y, 0.5), "a mix key without mixY takes mixX");

   const OrderedJson saved = toSpineJson(loaded.document);
   check(
      saved["transform"][0]["order"] == 0 && saved["ik"][0]["order"] == 2 && saved["path"][0]["order"] == 3,
      "constraint orders are written without gaps"
   );
   check(saved["physics"][0]["order"] == 1, "physics keeps its place among the constraints, as in Spine");
   const SpineLoadResult again = loadSpineJson(writeTemporary("paths_saved.json", saved.dump()), {});
   check(again.ok, "the saved skeleton loads again");
   if (!again.ok)
   {
      return;
   }
   const Rig& reread = again.document.rig;
   check(
      (reread.pathConstraints.size() == 1) && (reread.pathConstraints[0].setup == constraint.setup) &&
         (reread.pathConstraints[0].rotateMode == constraint.rotateMode) && (*reread.findPath(0, "rope") == *path),
      "paths and path constraints survive a save"
   );
   const PathTimelines& rereadKeys = again.document.animations.at(0).paths.at(0);
   bool sameKeys = (rereadKeys.position.size() == timelines.position.size()) && (rereadKeys.mix.size() == timelines.mix.size());
   for (size_t i = 0; sameKeys && (i < timelines.position.size()); ++i)
   {
      sameKeys = (rereadKeys.position[i].frame == timelines.position[i].frame) &&
                 near(rereadKeys.position[i].value, timelines.position[i].value) &&
                 (rereadKeys.position[i].curve.type == timelines.position[i].curve.type);
   }
   check(sameKeys, "path keys survive a save");
   const WorldPose before = solveWorld(rig, samplePose(rig, swing, 6));
   const WorldPose after = solveWorld(reread, samplePose(reread, again.document.animations.at(0), 6));
   check(
      near(before.origin(2).x, after.origin(2).x, 1e-6) && near(before.origin(2).y, after.origin(2).y, 1e-6), "the saved rig moves the same"
   );
}

// The offsets that push every vertex of `path` (plain, on the root at the origin) by `push`.
VertexOffsets pushedBy(const PathAttachment& path, Vec2 push)
{
   const std::vector<Affine> bones{Affine{}};
   VertexOffsets offsets;
   const std::vector<Vec2> vertices = pathWorldVertices(path, bones, 0);
   for (int v = 0; v < static_cast<int>(vertices.size()); ++v)
   {
      pushPathVertexTo(path, bones, 0, v, vertices[v], vertices[v] + push, offsets);
   }
   return offsets;
}

void testPathDeformKeys(const Check& check)
{
   Rig rig = makeChainRig(straightPath());
   rig.pathConstraints[0].rotateMode = PathRotateMode::Tangent;
   Animation animation;
   const DeformTarget target{defaultSkinName, 0, "line"};
   setKey(animation.deforms[target], 0, VertexOffsets{});
   setKey(animation.deforms[target], 10, pushedBy(straightPath(), {0, 40}));
   check(near(solveWorld(rig, samplePose(rig, animation, 0)).origin(firstLink).y, 0, 1e-6), "a path without a push keeps its shape");
   check(
      near(solveWorld(rig, samplePose(rig, animation, 10)).origin(firstLink).y, 40, 1e-6), "a path deform key moves the path and the chain"
   );
   check(near(solveWorld(rig, samplePose(rig, animation, 5)).origin(firstLink).y, 20, 1e-6), "between deform keys the path eases over");

   // A vertex bound to a turned bone lands where it is pushed to.
   PathAttachment bound = straightPath();
   bound.vertices[1] = {{}, {{1, {10, 0}, 0.5}, {0, {0, 0}, 0.5}}};
   std::vector<Affine> bones(2);
   bones[1] = Affine::fromTransform({5, 3}, 30, {1, 1});
   const std::vector<Vec2> before = pathWorldVertices(bound, bones, 0);
   VertexOffsets offsets;
   pushPathVertexTo(bound, bones, 0, 1, before[1], {25, -15}, offsets);
   const std::vector<Vec2> after = pathWorldVertices(bound, bones, 0, offsets);
   check(
      (static_cast<int>(offsets.size()) == bound.influenceCount()) && near(after[1].x, 25, 1e-9) && near(after[1].y, -15, 1e-9) &&
         near(after[2].x, before[2].x, 1e-9),
      "pushing a bound path vertex moves it, and only it, to where it is dragged"
   );
   check(isPathVertexPushed(bound, offsets, 1) && !isPathVertexPushed(bound, offsets, 2), "a pushed path vertex is told apart");
}

// A rope path along x on the root, a two-bone chain following it, a skin "wavy" whose rope
// runs 100 higher, and deform keys for both skins' ropes.
const std::string skinnedRopeJson = R"({
   "skeleton": {"spine": "4.1.00"},
   "bones": [
      {"name": "root"},
      {"name": "tail1", "parent": "root", "length": 50},
      {"name": "tail2", "parent": "tail1", "x": 50, "length": 50}
   ],
   "slots": [{"name": "rope", "bone": "root", "attachment": "rope"}],
   "path": [{"name": "rope_follow", "bones": ["tail1", "tail2"], "target": "rope"}],
   "skins": [
      {"name": "default", "attachments": {"rope": {"rope": {"type": "path", "lengths": [300, 300], "vertexCount": 6,
         "vertices": [-100, 0, 0, 0, 100, 0, 200, 0, 300, 0, 400, 0]}}}},
      {"name": "wavy", "attachments": {"rope": {"rope": {"type": "path", "lengths": [300, 300], "vertexCount": 6,
         "vertices": [-100, 100, 0, 100, 100, 100, 200, 100, 300, 100, 400, 100]}}}}
   ],
   "animations": {"whip": {"attachments": {
      "default": {"rope": {"rope": {"deform": [{"time": 0}, {"time": 0.5, "vertices": [0, 40, 0, 40, 0, 40, 0, 40, 0, 40, 0, 40]}]}}},
      "wavy": {"rope": {"rope": {"deform": [{"time": 0.5, "offset": 1, "vertices": [-20, 0, -20, 0, -20, 0, -20, 0, -20, 0, -20]}]}}}
   }}}
})";

// Where tail1 starts on `frame` of the first animation, wearing `skin`.
double tailHeight(const SpineDocument& document, int skin, double frame)
{
   const Rig& rig = document.rig;
   return solveWorld(rig, samplePose(rig, document.animations.at(0), frame), skin).origin(firstLink).y;
}

void testSkinsAndDeformRoundTrip(const Check& check)
{
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("path_skins.json", skinnedRopeJson), {});
   check(loaded.ok && (loaded.document.rig.skins.size() == 1), "a skeleton with a path in a skin loads");
   if (!loaded.ok || loaded.document.rig.skins.empty())
   {
      return;
   }
   const SpineDocument& document = loaded.document;
   const int wavy = 0;
   check(near(tailHeight(document, defaultSkin, 0), 0, 1e-6), "the chain follows the default skin's path");
   check(
      near(tailHeight(document, wavy, 0), 100, 1e-6),
      "the chain follows the path of the skin shown, unpushed before the first deform key of that path"
   );
   check(near(tailHeight(document, defaultSkin, 15), 40, 1e-6), "path deform keys from Spine play");
   check(near(tailHeight(document, wavy, 15), 80, 1e-6), "a skin's path plays its own deform keys");

   const OrderedJson saved = toSpineJson(document);
   check(
      saved["skins"][1]["attachments"]["rope"]["rope"]["type"] == "path" &&
         saved["animations"]["whip"]["attachments"]["wavy"]["rope"]["rope"].contains("deform"),
      "a skin's path and its deform keys are saved in Spine's layout"
   );
   const SpineLoadResult again = loadSpineJson(writeTemporary("path_skins_saved.json", saved.dump()), {});
   check(again.ok, "the saved skeleton loads again");
   if (!again.ok)
   {
      return;
   }
   const Pose before = samplePose(document.rig, document.animations.at(0), 15);
   const Pose after = samplePose(again.document.rig, again.document.animations.at(0), 15);
   check(
      (again.document.rig.skins.at(0).paths == document.rig.skins.at(0).paths) && (after.deforms == before.deforms) &&
         (again.document.animations.at(0).deforms.size() == 2),
      "skin paths and path deform keys survive a save"
   );
   check(
      near(tailHeight(again.document, defaultSkin, 15), 40, 1e-6) && near(tailHeight(again.document, wavy, 15), 80, 1e-6),
      "the saved rig moves the same in every skin"
   );
}
}  // namespace

void testPaths(const Check& check)
{
   testSpacingModes(check);
   testPositionModes(check);
   testRotateModes(check);
   testMixes(check);
   testClosedAndStoredLengths(check);
   testOrderWithIk(check);
   testFollowRunsBeforeLegs(check);
   testBoundPath(check);
   testDrawAndFollow(check);
   testChainEnd(check);
   testRoundTrip(check);
   testPathDeformKeys(check);
   testSkinsAndDeformRoundTrip(check);
}
