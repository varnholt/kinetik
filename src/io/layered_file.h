#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "core/layered_image.h"

// The extensions of the layered drawings Kinetik imports: Photoshop (.psd) and Aseprite (.aseprite, .ase).
const std::vector<std::string>& layeredFileKinds();

// True for the layered drawings Kinetik imports.
bool isLayeredFile(const std::filesystem::path& path);

// Reads a layered drawing as its parts (see `partsOf` in io/layer_stack.h).
std::expected<LayeredImage, std::string> loadLayeredFile(const std::filesystem::path& path);
