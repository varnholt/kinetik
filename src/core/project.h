#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/animation_mixer.h"
#include "core/image.h"
#include "core/pose.h"
#include "core/sound.h"
#include "io/project_settings.h"
#include "io/spine_json.h"
#include "pixel/palette.h"

// Part images by name. Shared and never changed in place, so undo steps can hold them cheaply.
using PartImages = std::map<std::string, std::shared_ptr<const Image>>;

// The sound of an event: the file as it is, and what it holds.
struct Sound
{
   std::vector<uint8_t> file;
   SoundClip clip;            // empty when the file cannot be read
   std::vector<float> peaks;  // the outline the timeline draws (soundPeaks)
};

// Sounds by file name in the sounds folder ("step.wav"). Shared and never changed, like the images.
using Sounds = std::map<std::string, std::shared_ptr<const Sound>>;

struct SavedPose
{
   std::string name;
   Pose pose;
};

// A rig, its animations, its part images and the pixel/export settings, as one unit.
//
// On disk: a Spine 4.x skeleton (JSON, or binary .skel) with its images folder, plus `<name>.kinetik.json` next
// to it for everything Spine does not hold (pixel conversion, timing, exports, poses).
class Project
{
public:
   // Opens a `.kinetik.json` (or an older `.puppet.json`), or a Spine `.json` or `.skel` (then the project file is created on save).
   static std::expected<Project, std::string> open(const std::filesystem::path& path);

   // A project without bones or parts yet, to be saved as `projectFile` and a Spine skeleton
   // file `skeletonName` next to it; its images go into a folder named after the project.
   static Project create(const std::filesystem::path& projectFile, const std::string& skeletonName);

   // Writes the skeleton, the project file and the part images changed since the last save.
   bool save();

   // Why the last save failed, when the reason is known.
   const std::string& saveError() const;

   // Gives a project that was never saved (or is saved elsewhere) its place on disk, as
   // `create` would: the next save writes everything there, images included.
   void moveTo(const std::filesystem::path& projectFile, const std::string& skeletonName);

   // Follows a copy of all its files, laid out as before, to `projectFile` in the copy: the next
   // save writes there, and the files of the copy are the ones watched for changes.
   void relocate(const std::filesystem::path& projectFile);

   const std::filesystem::path& projectFile() const
   {
      return _projectFile;
   }

   std::filesystem::path skeletonFile() const;
   std::filesystem::path resolve(const std::string& relative) const;

   const Image* image(const std::string& name) const;

   // Adds a part image called `name`, or `name_2`, `name_3`, ... if another picture has that
   // name; it is written to the images folder on the next save. Returns the name it got.
   std::string addImage(const std::string& name, Image image);

   // Replaces or adds a part image; it is written to the images folder on the next save.
   void setImage(const std::string& name, Image image);
   const PartImages& images() const
   {
      return _images;
   }

   // Puts back the images of an undo step.
   void restoreImages(PartImages images);

   // Reads the palette file, or takes the colours of the parts when there is none.
   void loadPalette();

   // Loads the images of all attachments in every skin that are not loaded yet, e.g. after a
   // skin got a new part.
   void loadMissingImages();

   // The sound an event names, or null when its file is missing.
   const Sound* sound(const std::string& name) const;

   // The clip of a sound that can be played, else null; the lookup of core/sound.h.
   const SoundClip* soundClip(const std::string& name) const;

   // Takes in the bytes of the sound file `name`, or why it cannot be used. It is written to the
   // sounds folder on the next save. Returns the name it got: another one if a different sound has it.
   std::expected<std::string, std::string> addSound(const std::string& name, std::vector<uint8_t> file);

   // Takes in the sounds of `events` copied from `source`, and names them as they are called here.
   void adoptSounds(const Project& source, std::vector<EventData>& events);

   // Loads the sounds of all events that are not loaded yet.
   void loadMissingSounds();

   // Every PNG in the images folder and its subfolders, as image names (no extension, `/` between folders).
   std::vector<std::string> imagesInFolder() const;

   // Reloads part images and the palette that changed on disk; true if anything changed.
   bool reloadChangedFiles();

   CellLayout cellOf(const Animation* animation) const;

   // Rig space (y up, root at 0) to large-art canvas pixels for a cell.
   Affine canvasView(const CellLayout& cell) const;
   int markerSlot() const;
   Vec2 gridPhase() const;

   SpineDocument spine;
   ProjectSettings settings;
   Palette palette;
   std::vector<SavedPose> poses;
   std::vector<MixSetup> mixSetups;  // the mix preview's saved setups

   // Keeps the timing of each animation in the settings, ready for saving.
   void storeTimings();

private:
   bool saveChangedImages() const;
   bool saveChangedSounds();
   bool isSoundNameTaken(const std::string& name, const std::vector<uint8_t>& file) const;
   void readPoses();
   nlohmann::ordered_json writePoses() const;

   std::filesystem::path _projectFile;
   std::string _saveError;
   PartImages _images;
   std::set<std::string> _unsavedImages;
   Sounds _sounds;
   std::set<std::string> _unsavedSounds;
   std::map<std::string, std::filesystem::file_time_type> _fileTimes;
};
