#include "exporters/spine_runtime_exporter.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <set>
#include <string_view>

#include "core/mesh_binding.h"
#include "exporters/texture_atlas.h"
#include "io/file_bytes.h"
#include "io/spine_43.h"
#include "io/spine_json.h"
#include "io/utf8_path.h"

namespace
{
constexpr const char* unnamedSkeleton = "skeleton";
constexpr const char* atlasPageSuffix = "_atlas";  // after the skeleton name when the sprite sheet has that name
// Runtimes compare only major.minor; the rest is the Spine editor's patch number.
constexpr const char* versionPatch = ".00";
constexpr const char* firstVersionSkippingIk = "4.2";
// Lists of moments rather than keys: nothing holds between them. Sequence pictures show their
// setup image before their first key in Kinetik too.
constexpr std::array<std::string_view, 3> momentLists{"events", "reset", "sequence"};

// Kinetik holds a timeline's first key from the start of the animation; a Spine runtime shows the
// setup pose until the first key. A key at the start with the first key's value makes the game
// show what the editor shows.
void holdFromStart(OrderedJson& keys)
{
   if (keys.empty() || !keys.front().is_object() || (keys.front().value("time", 0.0) <= 0.0))
   {
      return;
   }
   OrderedJson start = keys.front();
   start.erase("time");
   start.erase("curve");  // the value stays the same up to the first key
   keys.insert(keys.begin(), start);
}

// Spine 4.2 runtimes leave a two-bone IK alone when one of its bones does not inherit everything
// from its parent (Spine 4.1 still solves it): the artist should know before the game shows it.
void noteIkSkippedByRuntime(ExportJob& job, const std::string& writtenVersion)
{
   if (writtenVersion < firstVersionSkippingIk)
   {
      return;
   }
   const Rig& rig = job.project().spine.rig;
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      const auto partial = std::ranges::find_if(ik.bones, [&rig](int bone) { return rig.bones[bone].transform != TransformMode::Normal; });
      if ((ik.bones.size() == 2) && (partial != ik.bones.end()))
      {
         job.addNote(
            "Spine " + writtenVersion.substr(0, 3) + " games skip the IK " + ik.name + ", because " + rig.bones[*partial].name +
            " does not inherit everything (Properties > Inherits). Let it inherit everything, or export for Spine 4.1."
         );
      }
   }
}

// Calls holdFromStart on every list of keys below `node` (an animation, or a part of one).
void holdFirstKeys(OrderedJson& node)
{
   for (auto& [name, value] : node.items())
   {
      if (value.is_object())
      {
         holdFirstKeys(value);
      }
      else if (value.is_array() && (std::ranges::find(momentLists, name) == momentLists.end()))
      {
         holdFromStart(value);
      }
   }
}

// Every part image any skin uses: the runtime needs all of them in the atlas.
std::vector<NamedImage> partImages(ExportJob& job)
{
   const Project& project = job.project();
   std::vector<NamedImage> images;
   for (const std::string& name : project.spine.rig.imageNames())
   {
      const Image* image = project.image(name);
      if (image == nullptr)
      {
         job.addError("The part image " + name + " is missing, so the atlas lacks it");
         continue;
      }
      images.push_back({name, image, !isMeshImage(project.spine.rig, name)});
   }
   return images;
}
// The sounds of events go next to the skeleton, in the folder it names.
void writeSounds(ExportJob& job, const std::string& folderName)
{
   const Project& project = job.project();
   const std::filesystem::path folder = utf8Path(folderName);
   std::set<std::string> written;
   for (const EventData& event : project.spine.rig.events)
   {
      const Sound* sound = project.sound(event.audio);
      const std::filesystem::path name = utf8Path(event.audio);
      if ((sound == nullptr) || folder.is_absolute() || name.is_absolute() || !written.insert(event.audio).second)
      {
         continue;
      }
      const std::filesystem::path path = (job.folder() / folder / name).lexically_normal();
      job.record(writeFileBytes(path, sound->file), path);
   }
}
}  // namespace

std::string runtimeSkeletonName(const Project& project)
{
   const std::string stem = project.skeletonFile().stem().string();
   return stem.empty() ? std::string(unnamedSkeleton) : stem;
}

std::string atlasPageFileName(const std::string& name, size_t page)
{
   return (page == 0) ? (name + ".png") : (name + "_" + std::to_string(page + 1) + ".png");
}

const std::vector<std::string>& runtimeSpineVersions()
{
   static const std::vector<std::string> versions{"4.3", "4.2", "4.1"};
   return versions;
}

OrderedJson runtimeSkeleton(const Project& project, std::vector<std::string>* notes)
{
   // A runtime refuses a skeleton written for another version, so the file says the game's one.
   SpineDocument document = project.spine;
   const std::string version = project.settings.exports.spineVersion + versionPatch;
   document.original["skeleton"]["spine"] = version;
   std::vector<std::string> changes;
   if (!keepsConstraintsInOneList(version) && unlinkMeshesOfOtherSlots(document.rig))
   {
      changes.push_back("Parts that share a mesh of another part got a copy of it: sharing it needs Spine 4.3.");
   }
   if (!keepsConstraintsInOneList(version))
   {
      for (const SliderConstraintData& slider : document.rig.sliders)
      {
         changes.push_back("The slider " + slider.name + " is left out: sliders need Spine 4.3.");
      }
      document.rig.sliders.clear();
      for (Animation& animation : document.animations)
      {
         animation.sliders.clear();
      }
   }
   OrderedJson json = toSpineJson(document);
   if (!keepsConstraintsInOneList(version))
   {
      std::ranges::move(withoutNewerFeatures(json), std::back_inserter(changes));
   }
   if (notes != nullptr)
   {
      *notes = std::move(changes);
   }
   if (json.contains("animations"))
   {
      for (auto& [name, animation] : json["animations"].items())
      {
         holdFirstKeys(animation);
      }
   }
   const int marker = project.markerSlot();
   if ((marker < 0) || !json.contains("slots"))
   {
      return json;
   }
   for (OrderedJson& slot : json["slots"])
   {
      if (slot.value("name", "") == project.spine.rig.slots[marker].name)
      {
         slot.erase("attachment");
      }
   }
   return json;
}

std::string_view SpineRuntimeExporter::id() const
{
   return "spine";
}

std::string_view SpineRuntimeExporter::label() const
{
   return "Spine JSON + texture atlas";
}

std::vector<std::string_view> SpineRuntimeExporter::fileKinds() const
{
   return {".json", ".atlas", ".png"};
}

OutputStyle SpineRuntimeExporter::style() const
{
   return OutputStyle::Smooth;
}

bool SpineRuntimeExporter::isChosen(const ExportSettings& settings) const
{
   return settings.spineRuntime;
}

void SpineRuntimeExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.spineRuntime = isChosen;
}

void SpineRuntimeExporter::exportSkin(ExportJob& job) const
{
   // The skeleton and its atlas hold every skin; with every skin exported, the main folder has them.
   if (job.settings().everySkin && (job.skin() != defaultSkin))
   {
      return;
   }
   const Project& project = job.project();
   const std::string name = runtimeSkeletonName(project);
   const TextureAtlas atlas = packAtlas(partImages(job), job.settings().atlas);
   // The sprite sheet may have the skeleton's name too; its pages then get their own names, which
   // the .atlas text gives the runtime, instead of writing over the sheet.
   const bool isNameTaken = job.hasWritten(job.folder() / atlasPageFileName(name, 0));
   const std::string pageName = isNameTaken ? (name + atlasPageSuffix) : name;
   std::vector<std::string> pageFiles;
   for (size_t page = 0; page < atlas.pages.size(); ++page)
   {
      pageFiles.push_back(atlasPageFileName(pageName, page));
      job.writePng(atlas.pages[page], job.folder() / pageFiles.back());
   }
   const auto atlasPath = job.folder() / (name + ".atlas");
   std::ofstream out(atlasPath);
   out << atlasText(atlas, pageFiles);
   job.record(static_cast<bool>(out), atlasPath);

   const auto skeletonPath = job.folder() / (name + ".json");
   std::error_code error;
   if (std::filesystem::equivalent(skeletonPath, project.skeletonFile(), error))
   {
      job.addError("The export folder holds the project's own skeleton file; choose another folder so it is not overwritten");
      return;
   }
   std::vector<std::string> notes;
   const OrderedJson skeleton = runtimeSkeleton(project, &notes);
   for (const std::string& note : notes)
   {
      job.addNote(note);
   }
   job.writeJson(skeletonPath, skeleton);
   writeSounds(job, skeleton["skeleton"].value("audio", ""));
   noteIkSkippedByRuntime(job, skeleton["skeleton"].value("spine", ""));
}
