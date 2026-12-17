#pragma once

#include <nlohmann/json.hpp>

#include "exporters/frame_strip.h"

// Animation list in the game engine's format (data/sprites/animations.json): per animation
// the sheet texture, cell size, frame offset, origin and per-frame durations in ms; animations
// with events or hitboxes also get per-frame "frame_events" and "frame_hitboxes".
nlohmann::ordered_json engineAnimationsJson(const std::vector<SheetRow>& rows, const PackedSheet& sheet, const std::string& texture);
