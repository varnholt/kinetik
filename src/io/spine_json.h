#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/animation.h"
#include "core/rig.h"

using OrderedJson = nlohmann::ordered_json;

// Timing of one animation, which Spine files do not store per animation.
struct AnimationTiming
{
   double frameMilliseconds = 0;  // 0: use the skeleton's frame rate
   int frameCount = 0;            // 0: derive from the last key
   LoopMode loopMode = LoopMode::Loop;
   bool facesRight = true;
   std::optional<CellLayout> cell;
};

// A Spine 4.x skeleton (JSON) as the editor holds it. The original document is kept so that
// everything this editor does not edit (meshes, events, other timelines) survives a save.
struct SpineDocument
{
   Rig rig;
   std::vector<Animation> animations;
   std::filesystem::path imagesFolder;  // absolute
   std::filesystem::path soundsFolder;  // absolute; the sounds of events are in it
   double skeletonFps = 30;
   OrderedJson original;
};

struct SpineLoadResult
{
   bool ok = false;
   std::string error;
   SpineDocument document;
};

SpineLoadResult loadSpineJson(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings);

// The editor's document of a Spine JSON document read from `path` (which places the images folder).
SpineLoadResult
spineDocumentFrom(OrderedJson root, const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings);

// Writes the rig's setup pose and the animations back into the original document.
OrderedJson toSpineJson(const SpineDocument& document);
bool saveSpineJson(const SpineDocument& document, const std::filesystem::path& path);
