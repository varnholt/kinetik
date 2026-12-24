#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/pose.h"
#include "io/spine_json.h"

namespace
{
constexpr double childLength = 10;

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
   const auto path = emptyTestFolder("bone_transforms") / name;
   std::ofstream(path) << text;
   return path;
}

// A parent turned 90 degrees and stretched to twice its length and half its width, with a child
// of length 10 at its x = 10 that takes from it what `mode` says.
Rig stretchedParent(TransformMode mode)
{
   Rig rig;
   rig.bones.push_back({"parent", -1, {0, 0}, 90, {2, 0.5}, 10, ""});
   rig.bones.push_back({"child", 0, {10, 0}, 0, {1, 1}, childLength, ""});
   rig.bones[1].transform = mode;
   return rig;
}

Vec2 childTip(TransformMode mode)
{
   const Rig rig = stretchedParent(mode);
   return solveWorld(rig, setupPose(rig)).tip(1, childLength);
}

// The parent's world transform maps the child's x = 10 to (0, 20); its x axis points up with
// length 2 and its y axis to the left with length 0.5.
void testWorldTransforms(const Check& check)
{
   check(near(childTip(TransformMode::Normal), {0, 40}), "a normal bone turns and stretches with its parent");
   check(near(childTip(TransformMode::OnlyTranslation), {10, 20}), "an only-translation bone keeps its own rotation and size");
   // No turn, but the stretch along the parent's axes: the child's x axis is the parent's y axis,
   // half as long.
   check(near(childTip(TransformMode::NoRotationOrReflection), {5, 20}), "a no-rotation bone stretches but does not turn");
   check(near(childTip(TransformMode::NoScale), {0, 30}), "a no-scale bone turns but keeps its length");
   check(near(childTip(TransformMode::NoScaleOrReflection), {0, 30}), "a no-scale-or-reflection bone turns but keeps its length");

   // A parent mirrored upside down, a child turned 30 degrees: the child points 30 degrees down.
   Rig mirrored;
   mirrored.bones.push_back({"parent", -1, {0, 0}, 0, {1, -1}, 10, ""});
   mirrored.bones.push_back({"child", 0, {0, 0}, 30, {1, 1}, childLength, ""});
   const Vec2 down30{std::cos(std::numbers::pi / 6), -std::sin(std::numbers::pi / 6)};
   for (TransformMode mode : {TransformMode::NoScale, TransformMode::NoScaleOrReflection})
   {
      mirrored.bones[1].transform = mode;
      const Affine child = solveWorld(mirrored, setupPose(mirrored)).bones[1];
      const bool isMirrored = (mode == TransformMode::NoScale);
      check(
         near(child.applyToDirection({1, 0}), down30) && (child.isMirrored() == isMirrored),
         std::string(transformModeName(mode)) + (isMirrored ? " keeps the parent's mirroring" : " drops the parent's mirroring")
      );
   }
   mirrored.bones[1].transform = TransformMode::OnlyTranslation;
   check(!solveWorld(mirrored, setupPose(mirrored)).bones[1].isMirrored(), "an only-translation bone is never mirrored");
}

// Constraints and rig edits turn world transforms back into local ones: that must give the same
// world transform again, whatever the bone inherits.
void testLocalFromWorld(const Check& check)
{
   const Affine parent = Affine::fromTransform({3, 4}, 20, {2, 0.5});
   const BoneLocal local{{7, -2}, 40, {1.5, 0.8}};
   for (TransformMode mode : allTransformModes)
   {
      const Affine world = boneWorld(mode, parent, local);
      const BoneLocal back = boneLocalFromWorld(mode, parent, world);
      check(
         near(back.position, local.position, 1e-9) && near(back.rotation, local.rotation, 1e-9) && near(back.scale, local.scale, 1e-9),
         std::string("local from world undoes ") + transformModeName(mode)
      );
   }
}

void testSpineFiles(const Check& check)
{
   for (const std::string version : {"4.1.00", "4.2.00"})
   {
      const std::string key = (version >= "4.2") ? "inherit" : "transform";
      const std::string json = R"({"skeleton": {"spine": ")" + version + R"("}, "bones": [
         {"name": "root"},
         {"name": "a", "parent": "root", ")" +
                               key + R"(": "onlyTranslation"},
         {"name": "b", "parent": "root", ")" +
                               key + R"(": "noRotationOrReflection"},
         {"name": "c", "parent": "root", ")" +
                               key + R"(": "noScale"},
         {"name": "d", "parent": "root", ")" +
                               key + R"(": "noScaleOrReflection"},
         {"name": "e", "parent": "root"}
      ]})";
      const SpineLoadResult loaded = loadSpineJson(writeTemporary("modes.json", json), {});
      const Rig& rig = loaded.document.rig;
      const bool readsAll =
         loaded.ok && (rig.bones.size() == 6) && (rig.bones[1].transform == TransformMode::OnlyTranslation) &&
         (rig.bones[2].transform == TransformMode::NoRotationOrReflection) && (rig.bones[3].transform == TransformMode::NoScale) &&
         (rig.bones[4].transform == TransformMode::NoScaleOrReflection) && (rig.bones[5].transform == TransformMode::Normal);
      check(readsAll, "Spine " + version + " transform modes load under \"" + key + "\"");
      if (!readsAll)
      {
         continue;
      }

      SpineDocument edited = loaded.document;
      edited.rig.bones[1].transform = TransformMode::Normal;
      edited.rig.bones[5].transform = TransformMode::NoScale;
      const OrderedJson saved = toSpineJson(edited);
      check(
         !saved["bones"][1].contains(key) && (saved["bones"][2][key] == "noRotationOrReflection") &&
            (saved["bones"][4][key] == "noScaleOrReflection") && (saved["bones"][5][key] == "noScale"),
         "Spine " + version + " files get changed transform modes under \"" + key + "\", normal ones left out"
      );
      const SpineLoadResult again = loadSpineJson(writeTemporary("modes_saved.json", saved.dump()), {});
      const bool keepsModes =
         again.ok && std::ranges::equal(again.document.rig.bones, edited.rig.bones, {}, &BoneData::transform, &BoneData::transform);
      check(keepsModes, "transform modes survive a save in Spine " + version);
   }
}
}  // namespace

void testBoneTransforms(const Check& check)
{
   testWorldTransforms(check);
   testLocalFromWorld(check);
   testSpineFiles(check);
}
