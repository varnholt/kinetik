#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/animation.h"
#include "core/image.h"
#include "core/layered_image.h"
#include "io/spine_json.h"
#include "pixel/shrinker.h"

struct PixelSettings
{
   friend bool operator==(const PixelSettings&, const PixelSettings&) = default;

   int scale = 16;                 // large-art pixels per sprite pixel
   CellLayout cell;                // default sprite cell of all animations
   std::optional<Vec2> gridPhase;  // large-art pixels; empty: found from the marker slot
   std::string markerSlot;         // the slot that marks the pixel grid; empty: none
   std::string palette;            // empty: the colours come from the art
   ShrinkSettings shrink;
};

// How the part images are packed into texture atlas pages for game runtimes.
struct AtlasSettings
{
   friend bool operator==(const AtlasSettings&, const AtlasSettings&) = default;

   int padding = 2;          // transparent pixels between the parts and around the page
   int maxPageSize = 2048;   // the longest page side; more parts go onto more pages
   bool powerOfTwo = false;  // page sides 2^n, for old graphics hardware
   bool rotate = false;      // turn parts a quarter where that packs tighter
   bool trim = true;         // cut transparent borders off the parts
};

struct ExportSettings
{
   friend bool operator==(const ExportSettings&, const ExportSettings&) = default;

   std::string folder = "export";
   std::string sheetName = "spriteset";
   std::string namePrefix;
   std::string engineTexture;  // path written into the engine JSON; empty: the sheet image's own name
   bool bothDirections = true;
   bool mergeIdenticalFrames = true;
   bool engineSpriteset = true;
   bool asepriteSheet = true;
   bool gifs = true;
   bool spriteFrames = false;
   bool largeFrames = false;
   bool spineRuntime = false;         // Spine JSON with a texture atlas of the parts
   std::string spineVersion = "4.2";  // the Spine runtime the game loads them with: "4.2" or "4.1"
   bool pngSequences = false;         // smooth PNG frames
   bool videos = false;               // smooth video
   bool webPage = false;              // one HTML file that plays the character
   bool everySkin = false;            // every skin, each but the default one in a folder of its own
   int gifScale = 4;
   Rgba gifBackground{40, 40, 52, 255};
   double smoothScale = 1.0;  // size of the smooth output; 1: the art's own size
   std::string videoFormat = "mp4";
   double videoSeconds = 0;  // how long each video lasts, looping the animation; 0: one playthrough
   AtlasSettings atlas;
   std::set<std::string> pluginFormats;  // the ids of the plugin export formats chosen
};

// A sprite sheet with a JSON animation list to compare against (the game's own frames).
struct ReferenceSettings
{
   friend bool operator==(const ReferenceSettings&, const ReferenceSettings&) = default;

   std::string sheet;
   std::string animations;
   std::string animation;
};

// Everything the editor stores next to the Spine file: `<name>.kinetik.json` (older projects: `<name>.puppet.json`).
struct ProjectSettings
{
   std::string skeleton;
   PixelSettings pixel;
   ExportSettings exports;
   ReferenceSettings reference;
   std::string shownSkin;  // the skin the editor showed last; empty: the default skin
   std::map<std::string, AnimationTiming> timings;
   LayerSource layerSource;  // empty file: the parts were not imported from a layered drawing
   nlohmann::ordered_json poses = nlohmann::ordered_json::array();
   nlohmann::ordered_json mixes = nlohmann::ordered_json::array();  // the mix preview's setups
   std::map<std::string, double> meshDetails;                       // the detail each cut mesh was cut at, by "<skin>/<slot>/<attachment>"
};

std::optional<ProjectSettings> loadProjectSettings(const std::filesystem::path& path);
nlohmann::ordered_json toJson(const ProjectSettings& settings);
bool saveProjectSettings(const ProjectSettings& settings, const std::filesystem::path& path);

std::string loopModeName(LoopMode mode);
LoopMode loopModeFromName(const std::string& name);
