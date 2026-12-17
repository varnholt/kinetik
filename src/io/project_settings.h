#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "core/animation.h"
#include "core/image.h"
#include "core/layered_image.h"
#include "io/spine_json.h"
#include "pixel/shrinker.h"

struct PixelSettings
{
   int scale = 16;                 // large-art pixels per sprite pixel
   CellLayout cell;                // default sprite cell of all animations
   std::optional<Vec2> gridPhase;  // large-art pixels; empty: found from the marker slot
   std::string markerSlot = "grid_marker";
   std::string palette = "palette.json";
   ShrinkSettings shrink;
};

struct ExportSettings
{
   std::string folder = "export";
   std::string sheetName = "spriteset";
   std::string namePrefix = "player_";
   std::string engineTexture = "data/sprites/spriteset.png";  // path written into the engine JSON
   bool bothDirections = true;
   bool mergeIdenticalFrames = true;
   bool engineSpriteset = true;
   bool asepriteSheet = true;
   bool gifs = true;
   bool spriteFrames = false;
   bool largeFrames = false;
   bool everySkin = false;  // every skin, each but the default one in a folder of its own
   int gifScale = 4;
   Rgba gifBackground{40, 40, 52, 255};
};

// A sprite sheet with a JSON animation list to compare against (the game's own frames).
struct ReferenceSettings
{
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
   std::map<std::string, AnimationTiming> timings;
   LayerSource layerSource;  // empty file: the parts were not imported from a layered drawing
   nlohmann::ordered_json poses = nlohmann::ordered_json::array();
   nlohmann::ordered_json mixes = nlohmann::ordered_json::array();  // the mix preview's setups
};

std::optional<ProjectSettings> loadProjectSettings(const std::filesystem::path& path);
nlohmann::ordered_json toJson(const ProjectSettings& settings);
bool saveProjectSettings(const ProjectSettings& settings, const std::filesystem::path& path);

std::string loopModeName(LoopMode mode);
LoopMode loopModeFromName(const std::string& name);
