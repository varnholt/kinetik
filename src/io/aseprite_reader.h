#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>

#include "io/layer_stack.h"

// Reads the layers of an Aseprite file (.aseprite, .ase) as they are on the first frame: RGBA,
// grayscale and indexed sprites, raw or compressed cels. Tilemap layers are skipped.
std::expected<LayerStack, std::string> readAseprite(std::span<const uint8_t> bytes);
