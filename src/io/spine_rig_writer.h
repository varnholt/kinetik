#pragma once

#include <filesystem>

#include <nlohmann/json.hpp>

#include "core/rig.h"

// Writes the rig's structure into a Spine document: the bones with their parents and lengths,
// the slots in draw order, the default skin's images and the IK constraints. Entries the rig
// still has keep everything else the file said about them, and a value only changes in the
// text when it changes in the rig. Bone transforms and IK settings are written elsewhere.
void writeRigStructure(const Rig& rig, nlohmann::ordered_json& root);

// Writes a skeleton with only a root bone and creates its empty images folder, ready to be
// opened and filled in Rig mode.
bool saveEmptySkeleton(const std::filesystem::path& path);
