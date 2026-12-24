#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Spine's binary skeleton format (.skel), as Spine 4.2 writes it and its runtimes read it.
// Both directions go through the Spine JSON document, so a binary skeleton opens and saves with
// the same code as a JSON one. Binary files keep everything a runtime needs plus the editor
// extras (frame rate, images folder, colours of bones, mesh edges).

// The Spine JSON document a binary skeleton holds, or why it cannot be read.
std::expected<nlohmann::ordered_json, std::string> spineJsonFromBinary(std::span<const uint8_t> bytes);

// The binary skeleton of a Spine 4 JSON document, or why it cannot be written.
std::expected<std::vector<uint8_t>, std::string> spineBinaryFromJson(const nlohmann::ordered_json& root);
