#pragma once

#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/animation_mixer.h"
#include "core/image.h"
#include "core/pose.h"
#include "io/project_settings.h"
#include "io/spine_json.h"
#include "pixel/palette.h"

struct SavedPose
{
   std::string name;
   Pose pose;
};

// A rig, its animations, its part images and the pixel/export settings, as one unit.
//
// On disk: a Spine 4.x JSON skeleton with its images folder, plus `<name>.kinetik.json` next
// to it for everything Spine does not hold (pixel conversion, timing, exports, poses).
class Project
{
public:
   // Opens a `.kinetik.json` (or an older `.puppet.json`), or a Spine `.json` (then the project file is created on save).
   static std::expected<Project, std::string> open(const std::filesystem::path& path);

   bool save() const;

   const std::filesystem::path& projectFile() const
   {
      return _projectFile;
   }

   std::filesystem::path skeletonFile() const;
   std::filesystem::path resolve(const std::string& relative) const;

   const Image* image(const std::string& name) const;

   // Brings a PNG into the project's images folder (copied there unless it already is) and
   // loads it. Returns the image name parts refer to it by, or nothing if it cannot be read.
   std::optional<std::string> addImage(const std::filesystem::path& file);
   // Loads the images of all attachments in every skin that are not loaded yet, e.g. after a
   // skin got a new part.
   void loadMissingImages();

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
   void loadPalette();
   void readPoses();
   nlohmann::ordered_json writePoses() const;

   std::filesystem::path _projectFile;
   std::map<std::string, Image> _images;
   std::map<std::string, std::filesystem::file_time_type> _fileTimes;
};
