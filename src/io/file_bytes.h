#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// Whole files in and out, byte for byte. The path goes to the stream as it is, so every file name
// works, on Windows too, where a narrow file name cannot hold every character.

// The bytes of `file`, or nothing when it cannot be read.
std::optional<std::vector<uint8_t>> readFileBytes(const std::filesystem::path& file);

// Writes `bytes` to `file`, creating its folder first; false when the file could not be written.
bool writeFileBytes(const std::filesystem::path& file, std::span<const uint8_t> bytes);
bool writeFileBytes(const std::filesystem::path& file, std::string_view bytes);
