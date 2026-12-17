#pragma once

#include <nlohmann/json.hpp>

#include "core/frame_metadata.h"

// Events as [{"name": ..., "int": ..., "float": ..., "string": ...}]; values a key leaves at
// zero or empty are left out.
nlohmann::ordered_json eventsJson(const std::vector<FrameEvent>& events);

// Hitboxes as [{"name": ..., "points": [[x, y], ...]}] in sprite pixels from the frame's top-left.
nlohmann::ordered_json hitboxesJson(const std::vector<FrameHitbox>& hitboxes);

// Adds "events" and "hitboxes" to a frame's JSON object, each only when the frame has some.
void addFrameMetadata(nlohmann::ordered_json& frame, const FrameMetadata& metadata);
