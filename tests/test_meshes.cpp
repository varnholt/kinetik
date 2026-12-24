// Tests for meshes, weights and deform keys: cutting a picture into triangles, bending with the
// bones as the Spine runtimes do, keying pushed points, and the round trip through Spine JSON.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>

#include "check.h"
#include "core/mesh_binding.h"
#include "core/mesh_edits.h"
#include "core/mesh_generation.h"
#include "core/mesh_weights.h"
#include "core/physics.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "core/skins.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/texture_atlas.h"
#include "io/spine_json.h"

namespace
{
constexpr double tolerance = 1e-6;
const Rgba ink{200, 60, 40, 255};

bool near(Vec2 a, Vec2 b, double within = tolerance)
{
   return lengthOf(a - b) <= within;
}

std::filesystem::path temporaryFolder()
{
   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "meshes";
   std::filesystem::create_directories(folder);
   return folder;
}

// A picture with an L-shaped blob and a dot apart from it, on a transparent background.
Image blobPicture()
{
   Image image(40, 30);
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         const bool isL = ((x >= 6) && (x < 14) && (y >= 4) && (y < 26)) || ((x >= 6) && (x < 30) && (y >= 18) && (y < 26));
         const bool isDot = (x >= 34) && (x < 37) && (y >= 3) && (y < 6);
         image.at(x, y) = (isL || isDot) ? ink : Rgba{};
      }
   }
   return image;
}

double cross(Vec2 a, Vec2 b, Vec2 c)
{
   return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
}

bool isInAnyTriangle(const std::vector<Vec2>& points, const std::vector<int>& triangles, Vec2 p)
{
   for (size_t t = 0; (t + 2) < triangles.size(); t += 3)
   {
      const Vec2 a = points[triangles[t]];
      const Vec2 b = points[triangles[t + 1]];
      const Vec2 c = points[triangles[t + 2]];
      const double d1 = cross(a, b, p);
      const double d2 = cross(b, c, p);
      const double d3 = cross(c, a, p);
      const bool hasNegative = (d1 < 0) || (d2 < 0) || (d3 < 0);
      const bool hasPositive = (d1 > 0) || (d2 > 0) || (d3 > 0);
      if (!(hasNegative && hasPositive))
      {
         return true;
      }
   }
   return false;
}

void testMeshCoversPicture(const Check& check)
{
   const Image picture = blobPicture();
   for (double detail : {0.0, defaultMeshDetail, 1.0})
   {
      const MeshLayout layout = generateMeshLayout(picture, detail);
      const std::string at = " (detail " + std::to_string(detail) + ")";
      check(layout.hullLength >= 3, "a mesh has an outline" + at);
      bool coversAll = true;
      for (int y = 0; y < picture.height; ++y)
      {
         for (int x = 0; x < picture.width; ++x)
         {
            if (picture.at(x, y).a > 0)
            {
               coversAll = coversAll && isInAnyTriangle(layout.points, layout.triangles, {x + 0.5, y + 0.5});
            }
         }
      }
      check(coversAll, "every drawn pixel lies in a triangle" + at);
      const bool staysOnPicture = std::ranges::all_of(
         layout.points, [&](Vec2 p) { return (p.x >= 0) && (p.y >= 0) && (p.x <= picture.width) && (p.y <= picture.height); }
      );
      check(staysOnPicture, "mesh points stay on the picture" + at);
      bool hasArea = true;
      for (size_t t = 0; (t + 2) < layout.triangles.size(); t += 3)
      {
         const int a = layout.triangles[t];
         const int b = layout.triangles[t + 1];
         const int c = layout.triangles[t + 2];
         hasArea = hasArea && (std::abs(cross(layout.points[a], layout.points[b], layout.points[c])) > 1e-9);
      }
      check(hasArea, "no triangle is flat" + at);
   }
   const MeshLayout coarse = generateMeshLayout(picture, 0.0);
   const MeshLayout fine = generateMeshLayout(picture, 1.0);
   check(fine.points.size() > coarse.points.size(), "more detail gives more points");

   // A long thin part, like a tail: points all along it, not only at its ends.
   Image tail(400, 20);
   for (int y = 2; y < 18; ++y)
   {
      for (int x = 0; x < tail.width; ++x)
      {
         tail.at(x, y) = ink;
      }
   }
   const MeshLayout tailLayout = generateMeshLayout(tail, defaultMeshDetail);
   std::vector<double> along;
   for (const Vec2& p : tailLayout.points)
   {
      along.push_back(p.x);
   }
   std::ranges::sort(along);
   double widestGap = 0;
   for (size_t i = 1; i < along.size(); ++i)
   {
      widestGap = std::max(widestGap, along[i] - along[i - 1]);
   }
   check(widestGap <= tail.height, "a long thin part has points all along it, so it bends anywhere");

   Image empty(8, 8);
   const MeshLayout whole = generateMeshLayout(empty, defaultMeshDetail);
   const bool coversRectangle =
      isInAnyTriangle(whole.points, whole.triangles, {0.5, 0.5}) && isInAnyTriangle(whole.points, whole.triangles, {7.5, 7.5});
   check(coversRectangle, "a picture without drawn pixels gets its rectangle");
}

// An arm: upper arm along +x from the shoulder, forearm from the elbow, both under a root.
Rig makeArmRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"upper", 0, {10, 20}, 0, {1, 1}, 40, ""});
   rig.bones.push_back({"lower", 1, {40, 0}, 0, {1, 1}, 40, ""});
   SlotData slot;
   slot.name = "arm";
   slot.bone = 1;
   slot.setupAttachment = "arm";
   RegionAttachment arm;
   arm.name = "arm";
   arm.position = {40, 0};  // the picture spans both bones
   arm.width = 90;
   arm.height = 20;
   slot.attachments.push_back(arm);
   rig.slots.push_back(slot);
   return rig;
}

Image armPicture()
{
   Image image(90, 20);
   for (int y = 3; y < 17; ++y)
   {
      for (int x = 2; x < 88; ++x)
      {
         image.at(x, y) = ink;
      }
   }
   return image;
}

double weightTotal(const std::vector<BoneInfluence>& influences)
{
   double total = 0;
   for (const BoneInfluence& influence : influences)
   {
      total += influence.weight;
   }
   return total;
}

bool weightsAddUpToOne(const Mesh& mesh)
{
   return std::ranges::all_of(mesh.influences, [](const auto& point) { return std::abs(weightTotal(point) - 1.0) < tolerance; });
}

// Spine's Bone.updateWorldTransform for bones without shear in the normal transform mode, written
// out as the runtimes do it.
struct SpineBone
{
   double a = 1, b = 0, c = 0, d = 1, worldX = 0, worldY = 0;
};

std::vector<SpineBone> spineWorld(const Rig& rig, const Pose& pose)
{
   std::vector<SpineBone> world(rig.bones.size());
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const BoneLocal& local = pose.bones[i];
      const double rotation = local.rotation * std::numbers::pi / 180.0;
      const double rotationY = (local.rotation + 90.0) * std::numbers::pi / 180.0;
      const double la = std::cos(rotation) * local.scale.x;
      const double lb = std::cos(rotationY) * local.scale.y;
      const double lc = std::sin(rotation) * local.scale.x;
      const double ld = std::sin(rotationY) * local.scale.y;
      const int parent = rig.bones[i].parent;
      if (parent < 0)
      {
         world[i] = {la, lb, lc, ld, local.position.x, local.position.y};
         continue;
      }
      const SpineBone& p = world[parent];
      world[i] = {
         (p.a * la) + (p.b * lc),
         (p.a * lb) + (p.b * ld),
         (p.c * la) + (p.d * lc),
         (p.c * lb) + (p.d * ld),
         (p.a * local.position.x) + (p.b * local.position.y) + p.worldX,
         (p.c * local.position.x) + (p.d * local.position.y) + p.worldY
      };
   }
   return world;
}

// VertexAttachment.computeWorldVertices for a weighted mesh with a deform.
std::vector<Vec2> spineMeshPoints(const Mesh& mesh, const std::vector<SpineBone>& world, const VertexOffsets& deform)
{
   std::vector<Vec2> points;
   size_t f = 0;
   for (const auto& influences : mesh.influences)
   {
      double wx = 0;
      double wy = 0;
      for (const BoneInfluence& influence : influences)
      {
         const SpineBone& bone = world[influence.bone];
         const double vx = influence.position.x + (deform.empty() ? 0.0 : deform[f].x);
         const double vy = influence.position.y + (deform.empty() ? 0.0 : deform[f].y);
         ++f;
         wx += ((vx * bone.a) + (vy * bone.b) + bone.worldX) * influence.weight;
         wy += ((vx * bone.c) + (vy * bone.d) + bone.worldY) * influence.weight;
      }
      points.push_back({wx, wy});
   }
   return points;
}

void testWeights(const Check& check)
{
   const Rig rig = makeArmRig();
   const Image picture = armPicture();
   Mesh mesh = meshFromPicture(rig.slots[0].attachments[0], picture, 1, defaultMeshDetail);
   const std::vector<Vec2> before = meshWorldPoints(mesh, setupWorld(rig));
   autoWeights(rig, 0, mesh);
   check(weightsAddUpToOne(mesh), "auto weights add up to 1 on every point");
   const std::vector<Vec2> after = meshWorldPoints(mesh, setupWorld(rig));
   bool staysInPlace = true;
   for (size_t i = 0; i < before.size(); ++i)
   {
      staysInPlace = staysInPlace && near(before[i], after[i], 1e-6);
   }
   check(staysInPlace, "weighting a mesh leaves its points where they are");

   // The point nearest the hand follows the forearm, the one nearest the shoulder the upper arm.
   const WorldPose world = setupWorld(rig);
   size_t nearHand = 0;
   size_t nearShoulder = 0;
   for (size_t i = 0; i < after.size(); ++i)
   {
      nearHand = (after[i].x > after[nearHand].x) ? i : nearHand;
      nearShoulder = (after[i].x < after[nearShoulder].x) ? i : nearShoulder;
   }
   const std::vector<double> lower = weightsOf(mesh, 2);
   check(lower[nearHand] > 0.8, "auto weights: the hand end follows the forearm");
   check(lower[nearShoulder] < 0.2, "auto weights: the shoulder end follows the upper arm");

   Mesh painted = mesh;
   paintWeights(rig, 0, painted, {WeightBrush::More, 2, world.origin(1), 30, 0.5});
   check(weightsAddUpToOne(painted), "painting more keeps the weights at 1");
   check(weightsOf(painted, 2)[nearShoulder] > lower[nearShoulder], "painting more raises the bone's weight under the brush");
   paintWeights(rig, 0, painted, {WeightBrush::Less, 2, after[nearHand], 30, 0.5});
   check(weightsAddUpToOne(painted), "painting less keeps the weights at 1");
   check(weightsOf(painted, 2)[nearHand] < lower[nearHand], "painting less lowers it");
   paintWeights(rig, 0, painted, {WeightBrush::Smooth, 2, world.origin(2), 40, 1.0});
   check(weightsAddUpToOne(painted), "smoothing keeps the weights at 1");
}

void testBendingLikeSpine(const Check& check)
{
   const Rig rig = makeArmRig();
   Mesh mesh = meshFromPicture(rig.slots[0].attachments[0], armPicture(), 1, defaultMeshDetail);
   autoWeights(rig, 0, mesh);
   Pose bent = setupPose(rig);
   bent.bones[1].rotation = 25;
   bent.bones[2].rotation = 70;
   bent.bones[2].scale = {1.2, 0.9};
   VertexOffsets deform(mesh.influenceCount());
   for (size_t i = 0; i < deform.size(); ++i)
   {
      deform[i] = {std::sin(static_cast<double>(i)), std::cos(static_cast<double>(i) * 0.5)};
   }
   const std::vector<Vec2> ours = meshWorldPoints(mesh, solveWorld(rig, bent), deform);
   const std::vector<Vec2> spine = spineMeshPoints(mesh, spineWorld(rig, bent), deform);
   bool isSame = ours.size() == spine.size();
   for (size_t i = 0; isSame && (i < ours.size()); ++i)
   {
      isSame = near(ours[i], spine[i], 1e-6);
   }
   check(isSame, "bending a bone moves weighted points (with a deform) as Spine's runtimes do");

   const std::vector<Vec2> setup = meshWorldPoints(mesh, setupWorld(rig));
   size_t nearHand = 0;
   for (size_t i = 0; i < setup.size(); ++i)
   {
      nearHand = (setup[i].x > setup[nearHand].x) ? i : nearHand;
   }
   Pose forearmUp = setupPose(rig);
   forearmUp.bones[2].rotation = 90;
   const std::vector<Vec2> raised = meshWorldPoints(mesh, solveWorld(rig, forearmUp));
   check(raised[nearHand].y > setup[nearHand].y + 30, "turning the forearm up lifts the hand end of the picture");
}

void testPushingPoints(const Check& check)
{
   const Rig rig = makeArmRig();
   Mesh mesh = meshFromPicture(rig.slots[0].attachments[0], armPicture(), 1, defaultMeshDetail);
   autoWeights(rig, 0, mesh);
   Pose bent = setupPose(rig);
   bent.bones[2].rotation = 45;
   const WorldPose world = solveWorld(rig, bent);
   VertexOffsets offsets;
   const int point = mesh.pointCount() / 2;
   const Vec2 from = meshWorldPoints(mesh, world)[point];
   const Vec2 target = from + Vec2{5, -7};
   pushPointTo(mesh, world, point, from, target, offsets);
   const std::vector<Vec2> pushed = meshWorldPoints(mesh, world, offsets);
   check(near(pushed[point], target), "a dragged point lands where it was dropped, whatever its weights");
   check(near(pushed[0], meshWorldPoints(mesh, world)[0]), "the other points stay");

   Animation animation;
   animation.frameCount = 10;
   const DeformTarget deformed{defaultSkinName, 0, "arm"};
   setKey(animation.deforms[deformed], 0, VertexOffsets{});
   setKey(animation.deforms[deformed], 8, offsets);
   animation.deforms[deformed].front().curve = {CurveType::Bezier, {0.5, 0.0, 0.5, 1.0}};
   const Pose halfway = samplePose(rig, animation, 4);
   const double progress = animation.deforms[deformed].front().curve.progressAt(0.5);
   const VertexOffsets& sampled = halfway.deforms.at(deformed);
   check(near(sampled[0], offsets[0] * progress), "deform keys blend along their curve");
   const Pose eased = samplePose(rig, animation, 2);
   const double early = animation.deforms[deformed].front().curve.progressAt(0.25);
   check(early < 0.25, "an ease-in deform curve starts slowly");
   check(near(eased.deforms.at(deformed)[1], offsets[1] * early), "deform keys follow the curve's shape");

   // With follow-through, the swayed frames keep the pushed points and bend the mesh with the sway.
   Rig swaying = rig;
   PhysicsConstraintData sway;
   sway.name = "sway";
   sway.bone = 2;
   swaying.physicsConstraints.push_back(sway);
   setKey(animation.bones[1].rotate, 0, 0.0);
   setKey(animation.bones[1].rotate, 8, 60.0);
   const Pose swayed = framePose(swaying, animation, 4);
   check(swayed.deforms.contains(deformed) && near(swayed.deforms.at(deformed)[0], sampled[0]), "swayed frames keep the pushed points");
}

Project makeArmProject(const std::string& name)
{
   Project project = Project::create(temporaryFolder() / (name + ".kinetik.json"), name + ".json");
   project.spine.rig = makeArmRig();
   project.setImage("arm", armPicture());
   return project;
}

RegionAttachment& armOf(Project& project)
{
   return project.spine.rig.slots[0].attachments[0];
}

void testRenderingMeshes(const Check& check)
{
   Project project = makeArmProject("render");
   const Rig& rig = project.spine.rig;
   const Image& picture = *project.image("arm");
   auto render = [&](const Pose& pose, int samplesPerAxis = 1)
   {
      Image canvas(120, 80);
      RenderOptions options;
      options.view = Affine{1, 0, 0, -1, 5, 60};
      options.samplesPerAxis = samplesPerAxis;
      renderPose(rig, pose, solveWorld(rig, pose), [&](const std::string&) { return &picture; }, options, canvas);
      return canvas;
   };
   constexpr int smoothSamples = 4;
   const Image plain = render(setupPose(rig));
   const Image plainSmooth = render(setupPose(rig), smoothSamples);
   makeBendable(project, 0, armOf(project), defaultMeshDetail);
   check(armOf(project).mesh.has_value(), "a part becomes a mesh in one step");
   auto differentPixels = [](const Image& l, const Image& r)
   {
      int different = 0;
      for (size_t i = 0; i < l.pixels.size(); ++i)
      {
         const Rgba a = l.pixels[i];
         const Rgba b = r.pixels[i];
         const int channel = std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
         different += (channel > 2) ? 1 : 0;
      }
      return different;
   };
   check(differentPixels(plain, render(setupPose(rig))) == 0, "a picture turned into a mesh looks exactly as before");
   check(differentPixels(plainSmooth, render(setupPose(rig), smoothSamples)) == 0, "... also smooth, with no seams between its triangles");

   Pose bent = setupPose(rig);
   bent.bones[2].rotation = 90;
   const Image bentImage = render(bent);
   // The straight arm lies between canvas rows 30 and 50; the forearm turned up reaches above.
   auto drawnAbove = [](const Image& image, int row)
   {
      int count = 0;
      for (int y = 0; y < row; ++y)
      {
         for (int x = 0; x < image.width; ++x)
         {
            count += (image.at(x, y).a > 0) ? 1 : 0;
         }
      }
      return count;
   };
   check(drawnAbove(bentImage, 25) > 50, "a bent arm draws its forearm where the bone points");
   check(drawnAbove(plain, 25) == 0, "... where the straight arm had nothing");
}

void testRigEditsKeepMeshes(const Check& check)
{
   Project project = makeArmProject("rig_edits");
   makeBendable(project, 0, armOf(project), defaultMeshDetail);
   const std::vector<Vec2> before = meshWorldPoints(*armOf(project).mesh, setupWorld(project.spine.rig));
   auto isUnmoved = [&]
   {
      const std::vector<Vec2> now = meshWorldPoints(*armOf(project).mesh, setupWorld(project.spine.rig));
      bool same = now.size() == before.size();
      for (size_t i = 0; same && (i < now.size()); ++i)
      {
         same = near(now[i], before[i], 1e-6);
      }
      return same;
   };
   movePivot(project.spine.rig, 2, {45, 25});
   check(isUnmoved(), "moving a joint leaves the mesh in place");
   aimBone(project.spine.rig, 2, {100, 30});
   check(isUnmoved(), "turning a bone in Rig mode leaves the mesh in place");
   deleteBone(project, project.spine.rig.findBone("lower"));
   check(isUnmoved(), "deleting a bone hands its points to the bone above, in place");
   check(weightsAddUpToOne(*armOf(project).mesh), "... and the weights still add up to 1");
   const int root = project.spine.rig.findBone("root");
   const bool followsKeptBones = std::ranges::all_of(
      armOf(project).mesh->influences,
      [&](const auto& point)
      {
         return std::ranges::all_of(
            point,
            [&](const BoneInfluence& influence)
            { return (influence.bone > root) && (influence.bone < static_cast<int>(project.spine.rig.bones.size())); }
         );
      }
   );
   check(followsKeptBones, "points only follow bones that still exist");
}

void testEditingPoints(const Check& check)
{
   Project project = makeArmProject("points");
   makeBendable(project, 0, armOf(project), 0.0);
   Rig& rig = project.spine.rig;
   Mesh& mesh = *armOf(project).mesh;
   const int count = mesh.pointCount();
   const Vec2 inside = setupWorld(rig).origin(2) + Vec2{3, 1};
   const int added = addPoint(rig, mesh, inside);
   check((added == count) && (mesh.pointCount() == count + 1), "a point can be added inside the mesh");
   check(near(meshWorldPoints(mesh, setupWorld(rig))[added], inside), "the new point sits where it was clicked");
   check(isInAnyTriangle(meshWorldPoints(mesh, setupWorld(rig)), mesh.triangles, inside), "the triangles include the new point");
   check(weightsAddUpToOne(mesh), "a new point takes the weights around it");
   check(addPoint(rig, mesh, {-500, -500}) == -1, "a click off the mesh adds nothing");

   // A deform key survives the point being removed: the other points are pushed as before.
   Animation animation;
   animation.frameCount = 4;
   const DeformTarget deformed{defaultSkinName, 0, "arm"};
   VertexOffsets offsets;
   const WorldPose world = setupWorld(rig);
   const Vec2 last = meshWorldPoints(mesh, world)[count - 1];
   pushPointTo(mesh, world, count - 1, last, last + Vec2{0, 6}, offsets);
   setKey(animation.deforms[deformed], 2, offsets);
   project.spine.animations.push_back(animation);
   const Mesh before = mesh;
   check(removePoint(rig, mesh, added), "a point can be removed");
   carryDeformKeys(project, 0, "arm", before, mesh);
   const VertexOffsets& carried = project.spine.animations[0].deforms.at(deformed).front().value;
   check(near(meshWorldPoints(mesh, world, carried)[count - 1], last + Vec2{0, 6}), "deform keys carry over when points change");

   Mesh triangle;
   triangle.uvs = {{0, 0}, {1, 0}, {0, 1}};
   triangle.influences = {{{1, {0, 0}, 1}}, {{1, {10, 0}, 1}}, {{1, {0, 10}, 1}}};
   triangle.triangles = {0, 1, 2};
   triangle.hullLength = 3;
   check(!removePoint(rig, triangle, 0), "an outline keeps at least three points");
}

const char* const spineMeshFile = R"({
 "skeleton": {"spine": "4.0.64", "images": "./"},
 "bones": [{"name": "root"}, {"name": "tail", "parent": "root", "length": 20}],
 "slots": [{"name": "flag", "bone": "tail", "attachment": "flag"}],
 "skins": [{"name": "default", "attachments": {"flag": {"flag": {
   "type": "mesh", "uvs": [0, 0, 1, 0, 1, 1, 0, 1], "triangles": [0, 1, 2, 0, 2, 3],
   "vertices": [0, 10, 20, 10, 20, -10, 0, -10], "hull": 4, "width": 20, "height": 20
 }}}}],
 "animations": {"wave": {"deform": {"default": {"flag": {"flag": [
   {"vertices": [0, 0]},
   {"time": 0.5, "offset": 2, "vertices": [0, 10], "curve": [0.25, 0.5, 0.375, 1]},
   {"time": 1}
 ]}}}}}
})";

void testSpineMeshFiles(const Check& check)
{
   const auto file = temporaryFolder() / "flag.json";
   std::ofstream(file) << spineMeshFile;
   const SpineLoadResult loaded = loadSpineJson(file, {});
   check(loaded.ok, "a Spine file with a mesh loads");
   if (!loaded.ok)
   {
      return;
   }
   const Rig& rig = loaded.document.rig;
   const RegionAttachment* flag = rig.findAttachment(0, "flag");
   check((flag != nullptr) && flag->mesh && (flag->mesh->pointCount() == 4), "its mesh is read");
   const Animation& wave = loaded.document.animations.front();
   const DeformTarget deformed{defaultSkinName, 0, "flag"};
   check(wave.deforms.contains(deformed), "Spine 4.0 deform timelines are read");
   const Pose top = samplePose(rig, wave, wave.deforms.at(deformed)[1].frame);
   const std::vector<Vec2> points = meshWorldPoints(*flag->mesh, solveWorld(rig, top), top.deforms.at(deformed));
   check(near(points[1], {20, 20}), "a deform key pushes its point (offset and vertices as Spine writes them)");

   Image cloth(20, 20);
   cloth.clear(ink);
   Image canvas(40, 40);
   RenderOptions options;
   options.view = Affine{1, 0, 0, -1, 10, 20};
   renderPose(rig, top, solveWorld(rig, top), [&](const std::string&) { return &cloth; }, options, canvas);
   check(canvas.at(25, 2).a > 0, "the pushed mesh is drawn where its point went");
   check(canvas.at(5, 2).a == 0, "... and not beyond its triangles");

   const OrderedJson saved = toSpineJson(loaded.document);
   check(
      saved["animations"]["wave"].contains("deform") && !saved["animations"]["wave"].contains("attachments"),
      "deform keys stay in the layout of the file's Spine version"
   );
   check(
      saved["skins"][0]["attachments"]["flag"]["flag"] == OrderedJson::parse(spineMeshFile)["skins"][0]["attachments"]["flag"]["flag"],
      "an unchanged mesh is written back exactly"
   );
}

void testMeshRoundTrip(const Check& check)
{
   Project project = makeArmProject("round_trip");
   makeBendable(project, 0, armOf(project), defaultMeshDetail);
   Rig& rig = project.spine.rig;
   Skin outfit;
   outfit.name = "outfit";
   RegionAttachment sleeve = armOf(project);
   sleeve.path = "sleeve";
   sleeve.link = MeshLink{defaultSkinName, "arm", true};
   outfit.attachments.push_back({0, sleeve});
   rig.skins.push_back(outfit);

   Animation wave;
   wave.name = "wave";
   wave.frameCount = 10;
   const DeformTarget deformed{defaultSkinName, 0, "arm"};
   VertexOffsets offsets(armOf(project).mesh->influenceCount());
   offsets[3] = {2.5, -1.25};
   offsets.back() = {0, 4};
   setKey(wave.deforms[deformed], 0, VertexOffsets{});
   setKey(wave.deforms[deformed], 6, offsets);
   wave.deforms[deformed].front().curve = {CurveType::Bezier, {0.3, 0.1, 0.7, 0.9}};
   project.spine.animations.push_back(wave);

   const OrderedJson json = toSpineJson(project.spine);
   const OrderedJson& written = json["skins"][0]["attachments"]["arm"]["arm"];
   check(written.value("type", "") == "mesh", "a mesh is written as a Spine mesh");
   check(written["vertices"].size() > written["uvs"].size(), "weighted points are written with their bones");
   check(
      json["animations"]["wave"]["attachments"]["default"]["arm"]["arm"].contains("deform"), "deform keys are written as Spine 4.1 does"
   );

   const auto file = temporaryFolder() / "round_trip_saved.json";
   std::ofstream(file) << json.dump(1);
   std::map<std::string, AnimationTiming> timings;
   timings["wave"].frameMilliseconds = wave.frameMilliseconds;
   const SpineLoadResult reloaded = loadSpineJson(file, timings);
   check(reloaded.ok, "the saved mesh loads again");
   if (!reloaded.ok)
   {
      return;
   }
   const Rig& again = reloaded.document.rig;
   const Mesh& original = *armOf(project).mesh;
   const RegionAttachment* arm = again.findAttachment(0, "arm");
   bool isSame = (arm != nullptr) && arm->mesh && (arm->mesh->pointCount() == original.pointCount()) &&
                 (arm->mesh->triangles == original.triangles) && (arm->mesh->hullLength == original.hullLength);
   for (int p = 0; isSame && (p < original.pointCount()); ++p)
   {
      isSame = near(arm->mesh->uvs[p], original.uvs[p]) && (arm->mesh->influences[p].size() == original.influences[p].size());
      for (size_t i = 0; isSame && (i < original.influences[p].size()); ++i)
      {
         const BoneInfluence& a = arm->mesh->influences[p][i];
         const BoneInfluence& b = original.influences[p][i];
         isSame = (a.bone == b.bone) && near(a.position, b.position) && (std::abs(a.weight - b.weight) < tolerance);
      }
   }
   check(isSame, "a weighted mesh round-trips through Spine JSON");
   const RegionAttachment* linked = again.skins.empty() ? nullptr : again.skins[0].find(0, "arm");
   check(
      (linked != nullptr) && linked->link && (linked->link->parent == "arm") && linked->mesh &&
         (linked->mesh->pointCount() == original.pointCount()),
      "a linked mesh round-trips and shares its parent's mesh"
   );
   check(json["skins"][1]["attachments"]["arm"]["arm"].value("type", "") == "linkedmesh", "a skin's mesh is written as a linked mesh");

   const Animation& read = reloaded.document.animations.front();
   bool keysSame = read.deforms.contains(deformed) && (read.deforms.at(deformed).size() == 2);
   if (keysSame)
   {
      const auto& keys = read.deforms.at(deformed);
      keysSame = (keys[1].frame == 6) && near(keys[1].value[3], offsets[3]) && near(keys[1].value.back(), offsets.back()) &&
                 (keys[0].curve.type == CurveType::Bezier) && (std::abs(keys[0].curve.handles[1] - 0.1) < 1e-3);
   }
   check(keysSame, "deform keys and their curves round-trip");

   // A linked mesh plays its parent's deform keys.
   Pose pose = samplePose(again, read, 6);
   const int outfitSkin = 0;
   const VertexOffsets shown = poseDeformOf(again, pose, 0, outfitSkin, *linked);
   check((shown.size() == offsets.size()) && near(shown[3], offsets[3]), "a linked mesh in another skin plays its parent's deform keys");

   // Turned back into a plain picture, the part loses its mesh fields and deform keys.
   makeRigid(project, 0, armOf(project));
   const OrderedJson plain = toSpineJson(project.spine);
   const OrderedJson& region = plain["skins"][0]["attachments"]["arm"]["arm"];
   check(!region.contains("type") && !region.contains("uvs") && region.contains("x"), "a part made rigid is a region again");
   check(!plain["animations"]["wave"].contains("attachments"), "its deform keys are gone");
}
// A Spine runtime places a mesh's picture spots (0..1 of the whole image) in an atlas page from
// the region's trimmed offsets, as MeshAttachment.updateRegion does for unrotated regions.
Vec2 runtimePagePixel(const AtlasRegion& region, Vec2 spot)
{
   const double left = region.x - region.trimmedLeft;
   const double top = region.y - (region.originalHeight - region.trimmedBottom - region.height);
   return {left + (spot.x * region.originalWidth), top + (spot.y * region.originalHeight)};
}

void testRuntimeExport(const Check& check)
{
   const auto folder = temporaryFolder() / "runtime";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   Project project = makeArmProject("runtime");
   makeBendable(project, 0, armOf(project), defaultMeshDetail);
   Skin outfit;
   outfit.name = "outfit";
   const RegionAttachment base = armOf(project);
   outfit.attachments.push_back({0, swappedPart(base, project.image("arm"), "arm_red", nullptr)});
   project.spine.rig.skins.push_back(outfit);
   Image red = armPicture();
   for (Rgba& pixel : red.pixels)
   {
      pixel = (pixel.a > 0) ? Rgba{255, 0, 0, 255} : pixel;
   }
   project.setImage("arm_red", red);
   Animation still;
   still.name = "still";
   still.frameCount = 1;
   project.spine.animations.push_back(still);
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project.settings.exports, false);
   }
   project.settings.exports.spineRuntime = true;
   project.settings.exports.folder = (folder / "export").string();
   const ExportReport report = exportAnimations(project, {&project.spine.animations[0]}, {defaultSkin});
   check(report.errors.empty(), "a rig with meshes exports for game runtimes");
   std::ifstream atlasFile(folder / "export" / "runtime.atlas");
   const std::string atlas((std::istreambuf_iterator<char>(atlasFile)), std::istreambuf_iterator<char>());
   check(
      (atlas.find("\narm\n") != std::string::npos) && (atlas.find("\narm_red\n") != std::string::npos),
      "the atlas holds a mesh's picture and its skins' pictures"
   );
   std::ifstream skeletonFile(folder / "export" / "runtime.json");
   const OrderedJson skeleton = OrderedJson::parse(skeletonFile, nullptr, false);
   const bool isMesh = !skeleton.is_discarded() && (skeleton["skins"][0]["attachments"]["arm"]["arm"].value("type", "") == "mesh");
   const bool isLinked = !skeleton.is_discarded() && (skeleton["skins"][1]["attachments"]["arm"]["arm"].value("type", "") == "linkedmesh");
   check(isMesh && isLinked, "the runtime skeleton writes the mesh, and the skin's picture as a linked mesh on it");

   // Packed, every point of the mesh still shows its own spot of the picture; trimming leaves a
   // mesh's picture whole, since its outline reaches into the transparent border.
   const Image& picture = *project.image("arm");
   const TextureAtlas packed = packAtlas({{"arm", &picture, false}, {"other", &red}}, AtlasSettings{});
   const Mesh& mesh = *armOf(project).mesh;
   const auto arm = std::ranges::find(packed.regions, std::string("arm"), &AtlasRegion::name);
   bool isSameSpot = (arm != packed.regions.end()) && !arm->isRotated;
   for (int p = 0; isSameSpot && (p < mesh.pointCount()); ++p)
   {
      // A little inside the point, towards the middle, where the pixel is drawn for sure.
      const Vec2 spot = (mesh.uvs[p] * 0.9) + (Vec2{0.5, 0.5} * 0.1);
      const Vec2 page = runtimePagePixel(*arm, spot);
      const Rgba inPage = packed.pages[arm->page].at(static_cast<int>(page.x), static_cast<int>(page.y));
      const Rgba inPicture = picture.at(static_cast<int>(spot.x * picture.width), static_cast<int>(spot.y * picture.height));
      // Transparent pixels may take a neighbour's colour in the page (bleeding), but stay transparent.
      isSameSpot = (inPage.a == inPicture.a) && ((inPicture.a == 0) || (inPage == inPicture));
   }
   check(isSameSpot, "a runtime finds each mesh point's spot of the picture in the atlas");
}

// A mesh remembers the detail it was cut at, through saving and opening, until a point is placed
// by hand; then the Detail slider asks before cutting it again.
void testMeshRemembersItsDetail(const Check& check)
{
   Project project = makeArmProject("mesh_detail");
   makeBendable(project, 0, armOf(project), 0.7);
   check(armOf(project).mesh->detail == 0.7, "a cut mesh remembers its detail");
   check(project.save(), "the project with the mesh is saved");
   auto reopened = Project::open(project.projectFile());
   check(reopened && (armOf(*reopened).mesh->detail == 0.7), "the detail is there again after opening");

   Mesh& mesh = *armOf(project).mesh;
   addPoint(project.spine.rig, mesh, setupWorld(project.spine.rig).origin(2) + Vec2{3, 1});
   check(!mesh.detail.has_value(), "a point placed by hand makes it a hand-made mesh");
   check(project.save(), "the hand-made mesh is saved");
   reopened = Project::open(project.projectFile());
   check(reopened && !armOf(*reopened).mesh->detail.has_value(), "it is still hand-made after opening");
}

bool isAmong(const std::vector<int>& bones, int bone)
{
   return std::ranges::find(bones, bone) != bones.end();
}

// The artist chooses the bones a mesh follows and types exact weights; the points stay in place.
void testBindingBones(const Check& check)
{
   Project project = makeArmProject("binding");
   Rig& rig = project.spine.rig;
   rig.bones.push_back({"far", 0, {300, 300}, 0, {1, 1}, 10, ""});
   const int far = static_cast<int>(rig.bones.size()) - 1;
   makeBendable(project, 0, armOf(project), defaultMeshDetail);
   Mesh& mesh = *armOf(project).mesh;
   const std::vector<int> bound = boundBones(mesh);
   check(!bound.empty() && !isAmong(bound, far), "a new mesh is bound to the bones near it");
   const std::vector<Vec2> before = meshWorldPoints(mesh, setupWorld(rig));
   const auto staysInPlace = [&]
   {
      const std::vector<Vec2> after = meshWorldPoints(mesh, setupWorld(rig));
      return std::ranges::equal(before, after, [](Vec2 a, Vec2 b) { return near(a, b); });
   };

   bindBone(rig, mesh, far);
   check(isAmong(boundBones(mesh), far), "a bone can be added to the mesh's bones");
   check(std::ranges::all_of(weightsOf(mesh, far), [](double w) { return w == 0.0; }), "an added bone starts with no weight");
   check(staysInPlace(), "adding a bone moves no point");

   setWeight(rig, mesh, {0, 1}, far, 0.25);
   const std::vector<double> typed = weightsOf(mesh, far);
   check((std::abs(typed[0] - 0.25) < tolerance) && (std::abs(typed[1] - 0.25) < tolerance), "a typed weight is set exactly");
   check(weightsAddUpToOne(mesh) && staysInPlace(), "the other bones share the rest, and no point moves");
   paintWeights(rig, 0, mesh, {WeightBrush::More, bound.front(), before[0], 5, 1.0});
   check(isAmong(boundBones(mesh), far), "painting another bone keeps the mesh bound to the added one");

   check(unbindBone(rig, mesh, far), "a bone can be removed from the mesh's bones");
   check(!isAmong(boundBones(mesh), far), "it is gone from the list");
   check(weightsAddUpToOne(mesh) && staysInPlace(), "its share goes to the other bones, and no point moves");
   for (int bone : boundBones(mesh))
   {
      if (boundBones(mesh).size() > 1)
      {
         unbindBone(rig, mesh, bone);
      }
   }
   check(!unbindBone(rig, mesh, boundBones(mesh).front()), "the last bone stays");
}
}  // namespace

void testMeshes(const Check& check)
{
   testMeshCoversPicture(check);
   testWeights(check);
   testBendingLikeSpine(check);
   testPushingPoints(check);
   testRenderingMeshes(check);
   testRigEditsKeepMeshes(check);
   testEditingPoints(check);
   testBindingBones(check);
   testSpineMeshFiles(check);
   testMeshRoundTrip(check);
   testMeshRemembersItsDetail(check);
   testRuntimeExport(check);
}
