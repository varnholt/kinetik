#pragma once

#include <nlohmann/json.hpp>

#include "exporters/frame_strip.h"

// Sprite sheet data in Aseprite's "JSON hash" export format, which TexturePacker, Phaser,
// Godot importers and many engines read: frames with rectangles and durations, plus one
// frame tag per animation. Frames with events or hitboxes carry them in extra "events" and
// "hitboxes" fields, which readers that do not know them skip.
nlohmann::ordered_json asepriteSheetJson(const std::vector<SheetRow>& rows, const PackedSheet& sheet, const std::string& imageFile);
