// Loads Kinetik's Spine export (skeleton JSON and texture atlas) of every example character in the
// official Spine runtime, spine-cpp, and checks that the runtime poses each animation as Kinetik
// does: on every frame the bones' world transforms, the pictures each part shows, their colours,
// the draw order and the mesh points.
//
// Built only with KINETIK_SPINE_RUNTIME_CHECK, once per runtime version: the Spine Runtimes are
// under their own license, so they are used here to test and never shipped with Kinetik. Each
// character is exported for the runtime's version; one that needs a newer Spine (physics needs
// 4.2) is skipped.

#include <spine/spine.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "core/mesh_binding.h"
#include "core/pose.h"
#include "core/project.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/spine_runtime_exporter.h"
#include "io/spine_43.h"

namespace spine
{
SpineExtension* getDefaultExtension()
{
   return new DefaultSpineExtension();
}
}  // namespace spine

namespace
{
// The runtimes' interfaces differ between versions: the differences end here. From 4.3 on a skeleton
// keeps the animated pose and the one the constraints made of it apart; the latter is compared.
#if KINETIK_SPINE_RUNTIME_MINOR >= 3
using SlotList = spine::Array<spine::Slot*>;

spine::BonePose& posed(spine::Bone& bone)
{
   return bone.getAppliedPose();
}

spine::SlotPose& posed(spine::Slot& slot)
{
   return slot.getAppliedPose();
}

SlotList& drawOrderOf(spine::Skeleton& skeleton)
{
   return skeleton.getDrawOrder().getAppliedPose();
}

void showAnimation(spine::Skeleton& skeleton, spine::Animation& animation, float time)
{
   skeleton.setupPose();
   animation.apply(skeleton, time, time, false, nullptr, 1.0f, spine::MixFrom_Setup, false, false, false);
}

void meshPoints(spine::Skeleton& skeleton, spine::Slot& slot, spine::MeshAttachment& mesh, std::vector<float>& points)
{
   mesh.computeWorldVertices(skeleton, slot, 0, points.size(), points.data(), 0, 2);
}
#else
using SlotList = spine::Vector<spine::Slot*>;

spine::Bone& posed(spine::Bone& bone)
{
   return bone;
}

spine::Slot& posed(spine::Slot& slot)
{
   return slot;
}

SlotList& drawOrderOf(spine::Skeleton& skeleton)
{
   return skeleton.getDrawOrder();
}

void showAnimation(spine::Skeleton& skeleton, spine::Animation& animation, float time)
{
   skeleton.setToSetupPose();
   animation.apply(skeleton, time, time, false, nullptr, 1.0f, spine::MixBlend_Setup, spine::MixDirection_In);
}

void meshPoints(spine::Skeleton&, spine::Slot& slot, spine::MeshAttachment& mesh, std::vector<float>& points)
{
   mesh.computeWorldVertices(slot, 0, points.size(), points.data(), 0, 2);
}
#endif

// The runtimes compute in float and draw bezier easing as 10 straight pieces; Kinetik computes in
// double and eases exactly. Differences below these are invisible.
constexpr double positionTolerance = 0.25;  // pixels, plus the share below of the distance from the origin
constexpr double farPositionTolerance = 0.001;
constexpr double axisTolerance = 0.005;  // of the bone's axes (a, b, c, d)
constexpr double colorTolerance = 0.01;
// Where in each frame both are compared: a little after its start, so a key on the frame has been
// reached in both, whatever the rounding of its time in the file.
constexpr double framePart = 0.25;
// Enough reported differences to see the pattern; more would hide the summary.
constexpr int maxReportsPerAnimation = 6;
constexpr double millisecondsPerSecond = 1000.0;
constexpr const char* exporterId = "spine";

// Differences that have an issue of their own: reported, but they do not fail the check. An
// empty animation or runtime version stands for all of them.
struct KnownDifference
{
   std::string_view runtime;
   std::string_view character;
   std::string_view animation;
   const char* issue;
};

// None at the moment; add one with the issue that tracks it, for example
// KnownDifference{"4.2", "ninja", "idle", "#123: what differs"}.
constexpr std::array<KnownDifference, 0> knownDifferences{};

const KnownDifference* knownDifference(const std::string& character, const std::string& animation)
{
   const auto matches = [](std::string_view pattern, std::string_view value) { return pattern.empty() || (pattern == value); };
   const auto known = std::ranges::find_if(
      knownDifferences,
      [&](const KnownDifference& entry) {
         return matches(entry.runtime, KINETIK_SPINE_RUNTIME_VERSION) && (entry.character == character) &&
                matches(entry.animation, animation);
      }
   );
   return (known != knownDifferences.end()) ? &*known : nullptr;
}

// The atlas pages are images on disk; nothing is drawn, so no texture is made.
class NoTextureLoader : public spine::TextureLoader
{
public:
   void load(spine::AtlasPage&, const spine::String&) override
   {
   }

   void unload(void*) override
   {
   }
};

struct Counts
{
   int checked = 0;
   int skipped = 0;
   int failures = 0;
   int known = 0;  // differences with an issue of their own
};

// Reports differences of one animation, up to `maxReportsPerAnimation`.
class Differences
{
public:
   Differences(Counts& counts, std::string where, const KnownDifference* known) : _counts(counts), _where(std::move(where)), _known(known)
   {
      if (_known != nullptr)
      {
         std::printf("  known %s: %s\n", _where.c_str(), _known->issue);
      }
   }

   void add(int frame, const std::string& what)
   {
      ++((_known != nullptr) ? _counts.known : _counts.failures);
      if (++_reported <= maxReportsPerAnimation)
      {
         std::printf("  %s %s frame %d: %s\n", (_known != nullptr) ? "known" : "FAIL", _where.c_str(), frame, what.c_str());
      }
   }

   ~Differences()
   {
      if (_reported > maxReportsPerAnimation)
      {
         std::printf("  ... and %d more in %s\n", _reported - maxReportsPerAnimation, _where.c_str());
      }
   }

private:
   Counts& _counts;
   std::string _where;
   const KnownDifference* _known;
   int _reported = 0;
};

bool isNear(double a, double b, double tolerance)
{
   return std::abs(a - b) <= tolerance;
}

bool isSamePlace(double a, double b)
{
   return isNear(a, b, positionTolerance + farPositionTolerance * std::abs(a));
}

std::string text(const spine::String& value)
{
   return value.buffer() ? std::string(value.buffer()) : std::string();
}

std::string numbers(std::initializer_list<double> values)
{
   std::string result;
   for (double value : values)
   {
      char buffer[32];
      std::snprintf(buffer, sizeof(buffer), "%s%.3f", result.empty() ? "" : " ", value);
      result += buffer;
   }
   return result;
}

// The Spine version a skeleton file is written for, as "major.minor".
std::string writtenVersion(const std::filesystem::path& skeletonFile)
{
   std::ifstream in(skeletonFile);
   const OrderedJson json = OrderedJson::parse(in, nullptr, false);
   const std::string version = json.is_discarded() ? std::string() : json["skeleton"].value("spine", "");
   return version.substr(0, version.find('.', version.find('.') + 1));
}

void updateWorld(spine::Skeleton& skeleton)
{
#if KINETIK_SPINE_RUNTIME_MINOR >= 2
   // Kinetik's frames are compared without the sway of physics constraints.
   skeleton.updateWorldTransform(spine::Physics_None);
#else
   skeleton.updateWorldTransform();
#endif
}

void compareBones(const Rig& rig, const WorldPose& world, spine::Skeleton& skeleton, int frame, Differences& differences)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      spine::Bone* bone = skeleton.findBone(rig.bones[i].name.c_str());
      if (bone == nullptr)
      {
         differences.add(frame, "the runtime has no bone " + rig.bones[i].name);
         continue;
      }
      const Affine& own = world.bones[i];
      auto& placed = posed(*bone);
      const bool same = isSamePlace(own.tx, placed.getWorldX()) && isSamePlace(own.ty, placed.getWorldY()) &&
                        isNear(own.a, placed.getA(), axisTolerance) && isNear(own.b, placed.getB(), axisTolerance) &&
                        isNear(own.c, placed.getC(), axisTolerance) && isNear(own.d, placed.getD(), axisTolerance);
      if (!same)
      {
         differences.add(
            frame,
            "bone " + rig.bones[i].name + " is at " + numbers({own.tx, own.ty, own.a, own.b, own.c, own.d}) + " in Kinetik, " +
               numbers({placed.getWorldX(), placed.getWorldY(), placed.getA(), placed.getB(), placed.getC(), placed.getD()}) +
               " in the runtime (x y a b c d)"
         );
      }
   }
}

void compareMesh(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   int slot,
   const std::string& name,
   spine::Skeleton& skeleton,
   spine::Slot& runtimeSlot,
   int frame,
   Differences& differences
)
{
   const RegionAttachment* picture = rig.resolveAttachment(slot, name, defaultSkin);
   auto* mesh = dynamic_cast<spine::MeshAttachment*>(posed(runtimeSlot).getAttachment());
   if ((picture == nullptr) || !picture->mesh || (mesh == nullptr))
   {
      if ((picture != nullptr) && (picture->mesh.has_value() != (mesh != nullptr)))
      {
         differences.add(frame, "part " + rig.slots[slot].name + " is a mesh in only one of them");
      }
      return;
   }
   const auto offsets = pose.deforms.find(DeformTarget{defaultSkinName, slot, name});
   const std::vector<Vec2> own =
      meshWorldPoints(*picture->mesh, world, (offsets != pose.deforms.end()) ? offsets->second : VertexOffsets{});
   std::vector<float> points(mesh->getWorldVerticesLength());
   meshPoints(skeleton, runtimeSlot, *mesh, points);
   if (own.size() * 2 != points.size())
   {
      differences.add(
         frame,
         "mesh " + name + " has " + std::to_string(own.size()) + " points in Kinetik, " + std::to_string(points.size() / 2) +
            " in the runtime"
      );
      return;
   }
   for (size_t p = 0; p < own.size(); ++p)
   {
      if (!isSamePlace(own[p].x, points[p * 2]) || !isSamePlace(own[p].y, points[p * 2 + 1]))
      {
         differences.add(
            frame,
            "mesh " + name + " point " + std::to_string(p) + " is at " + numbers({own[p].x, own[p].y}) + " in Kinetik, " +
               numbers({points[p * 2], points[p * 2 + 1]}) + " in the runtime"
         );
         return;
      }
   }
}

void compareSlots(
   const Project& project,
   const Pose& pose,
   const WorldPose& world,
   spine::Skeleton& skeleton,
   int frame,
   Differences& differences
)
{
   const Rig& rig = project.spine.rig;
   for (size_t i = 0; i < rig.slots.size(); ++i)
   {
      const int slot = static_cast<int>(i);
      spine::Slot* runtimeSlot = skeleton.findSlot(rig.slots[i].name.c_str());
      if (runtimeSlot == nullptr)
      {
         differences.add(frame, "the runtime has no part " + rig.slots[i].name);
         continue;
      }
      // The pixel grid marker is an editing aid: the export hides it.
      const std::string own = (slot == project.markerSlot()) ? std::string() : pose.attachments[i].value_or("");
      const std::string shown = posed(*runtimeSlot).getAttachment() ? text(posed(*runtimeSlot).getAttachment()->getName()) : std::string();
      if (own != shown)
      {
         differences.add(frame, "part " + rig.slots[i].name + " shows \"" + own + "\" in Kinetik, \"" + shown + "\" in the runtime");
         continue;
      }
      const Color& color = pose.colors[i];
      const spine::Color& runtimeColor = posed(*runtimeSlot).getColor();
      if (!isNear(color.r, runtimeColor.r, colorTolerance) || !isNear(color.g, runtimeColor.g, colorTolerance) ||
          !isNear(color.b, runtimeColor.b, colorTolerance) || !isNear(color.a, runtimeColor.a, colorTolerance))
      {
         differences.add(
            frame,
            "part " + rig.slots[i].name + " is tinted " + numbers({color.r, color.g, color.b, color.a}) + " in Kinetik, " +
               numbers({runtimeColor.r, runtimeColor.g, runtimeColor.b, runtimeColor.a}) + " in the runtime"
         );
      }
      if (!own.empty())
      {
         compareMesh(rig, pose, world, slot, own, skeleton, *runtimeSlot, frame, differences);
      }
   }
}

void compareDrawOrder(const Rig& rig, const Pose& pose, spine::Skeleton& skeleton, int frame, Differences& differences)
{
   const DrawOrder order = completeDrawOrder(pose.drawOrder, static_cast<int>(rig.slots.size()));
   SlotList& runtimeOrder = drawOrderOf(skeleton);
   bool same = runtimeOrder.size() == order.size();
   for (size_t i = 0; same && (i < order.size()); ++i)
   {
      same = text(runtimeOrder[i]->getData().getName()) == rig.slots[order[i]].name;
   }
   if (!same)
   {
      differences.add(frame, "the parts are drawn in another order");
   }
}

void checkAnimation(
   const Project& project,
   const Animation& animation,
   spine::SkeletonData& data,
   const std::string& character,
   Counts& counts
)
{
   Differences differences(counts, character + " / " + animation.name, knownDifference(character, animation.name));
   spine::Animation* runtimeAnimation = data.findAnimation(animation.name.c_str());
   if (runtimeAnimation == nullptr)
   {
      differences.add(0, "the runtime has no animation " + animation.name);
      return;
   }
#if KINETIK_SPINE_RUNTIME_MINOR >= 3
   spine::Skeleton skeleton(data);
#else
   spine::Skeleton skeleton(&data);
#endif
   for (int frame = 0; frame < animation.frameCount; ++frame)
   {
      const double at = frame + framePart;
      const float time = static_cast<float>(at * animation.frameMilliseconds / millisecondsPerSecond);
      showAnimation(skeleton, *runtimeAnimation, time);
      updateWorld(skeleton);

      const Pose pose = samplePose(project.spine.rig, animation, at);
      const WorldPose world = solveWorld(project.spine.rig, pose);
      compareBones(project.spine.rig, world, skeleton, frame, differences);
      compareSlots(project, pose, world, skeleton, frame, differences);
      compareDrawOrder(project.spine.rig, pose, skeleton, frame, differences);
   }
   ++counts.checked;
}

const Exporter* spineExporter()
{
   for (const auto& exporter : exporters())
   {
      if (exporter->id() == exporterId)
      {
         return exporter.get();
      }
   }
   return nullptr;
}

// A folder of its own, so runs at the same time never share files.
std::filesystem::path emptyRunFolder()
{
   const std::string unique = std::to_string(std::random_device{}());
   const auto folder = std::filesystem::temp_directory_path() / ("kinetik_spine_runtime_" + unique);
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   return folder;
}

void checkCharacter(const std::filesystem::path& projectFile, const std::filesystem::path& folder, Counts& counts)
{
   const std::string character = projectFile.parent_path().parent_path().filename().string();
   auto project = Project::open(projectFile);
   if (!project)
   {
      std::printf("  FAIL %s: does not open: %s\n", character.c_str(), project.error().c_str());
      ++counts.failures;
      return;
   }
   // A character made for a newer Spine loses what the older ones lack; the export tells the artist.
   const std::string madeFor = project->spine.original["skeleton"].value("spine", "");
   if (keepsConstraintsInOneList(madeFor) && !keepsConstraintsInOneList(KINETIK_SPINE_RUNTIME_VERSION))
   {
      std::printf("  skip %s: made for Spine %s\n", character.c_str(), madeFor.c_str());
      ++counts.skipped;
      return;
   }
   project->moveTo(folder / character / projectFile.filename(), character);
   project->settings.exports.spineVersion = KINETIK_SPINE_RUNTIME_VERSION;
   std::vector<const Animation*> animations;
   for (const Animation& animation : project->spine.animations)
   {
      animations.push_back(&animation);
   }
   JobProgress progress;
   const ExportReport report = exportAnimations(*project, animations, {defaultSkin}, {spineExporter()}, progress);
   const std::filesystem::path exported = skinExportFolder(*project, defaultSkin);
   const std::string name = runtimeSkeletonName(*project);
   for (const std::string& note : report.notes)
   {
      std::printf("  note %s: %s\n", character.c_str(), note.c_str());
   }
   if (!report.errors.empty())
   {
      std::printf("  FAIL %s: the export reports: %s\n", character.c_str(), report.errors.front().c_str());
      ++counts.failures;
      return;
   }
   const std::filesystem::path skeletonFile = exported / (name + ".json");
   const std::string version = writtenVersion(skeletonFile);
   if (version != KINETIK_SPINE_RUNTIME_VERSION)
   {
      std::printf("  skip %s: written for Spine %s\n", character.c_str(), version.c_str());
      ++counts.skipped;
      return;
   }

   NoTextureLoader textures;
   spine::Atlas atlas((exported / (name + ".atlas")).string().c_str(), &textures);
   if (atlas.getPages().size() == 0)
   {
      std::printf("  FAIL %s: the runtime reads no page from the atlas\n", character.c_str());
      ++counts.failures;
      return;
   }
#if KINETIK_SPINE_RUNTIME_MINOR >= 3
   spine::SkeletonJson json(atlas);
#else
   spine::SkeletonJson json(&atlas);
#endif
   std::unique_ptr<spine::SkeletonData> data(json.readSkeletonDataFile(skeletonFile.string().c_str()));
   if (!data)
   {
      std::printf("  FAIL %s: the runtime does not load the skeleton: %s\n", character.c_str(), text(json.getError()).c_str());
      ++counts.failures;
      return;
   }
   std::printf("  %s: %zu animations\n", character.c_str(), animations.size());
   for (const Animation* animation : animations)
   {
      checkAnimation(*project, *animation, *data, character, counts);
   }
}
}  // namespace

int main(int argc, char** argv)
{
#if KINETIK_SPINE_RUNTIME_MINOR >= 3
   spine::Bone::setYDown(false);  // as Kinetik and the older runtimes: y points up
#endif
   if (argc < 2)
   {
      std::puts("usage: spine_runtime_check <folder with characters> [another folder ...]");
      return 2;
   }
   std::printf("Spine runtime %s (spine-cpp)\n", KINETIK_SPINE_RUNTIME_VERSION);
   Counts counts;
   const std::filesystem::path folder = emptyRunFolder();
   std::vector<std::filesystem::path> projects;
   for (int i = 1; i < argc; ++i)
   {
      for (const auto& entry : std::filesystem::recursive_directory_iterator(argv[i]))
      {
         if (entry.path().filename().string().ends_with(".kinetik.json"))
         {
            projects.push_back(entry.path());
         }
      }
   }
   std::ranges::sort(projects);
   for (const auto& project : projects)
   {
      checkCharacter(project, folder, counts);
   }
   std::error_code ignored;
   std::filesystem::remove_all(folder, ignored);
   std::printf(
      "%d animations checked, %d characters skipped, %d differences, %d known ones\n",
      counts.checked,
      counts.skipped,
      counts.failures,
      counts.known
   );
   return ((counts.failures == 0) && (counts.checked > 0)) ? 0 : 1;
}
