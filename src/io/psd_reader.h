#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>

#include "io/layer_stack.h"

// Reads the layers of a Photoshop file: 8 bits per channel, RGB, raw or RLE compressed, as
// Photoshop, Krita, GIMP and Affinity write them. Masks, effects and blend modes are ignored.
std::expected<LayerStack, std::string> readPsd(std::span<const uint8_t> bytes);
