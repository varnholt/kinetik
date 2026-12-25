#pragma once

#include <functional>

#include <nlohmann/json.hpp>

#include "core/rig.h"

// Spine JSON for paths: path attachments in any skin, path constraints, and the order all
// constraints run in.

// Reads the path attachments of a skin's `attachments` (slot name to attachments) and hands
// each to `add` with its slot.
void readPathAttachments(const nlohmann::ordered_json& attachments, const Rig& rig, const std::function<void(int, PathAttachment)>& add);

// Writes the paths of `skin` (`defaultSkin` or a skin's index) into that skin's `attachments`;
// paths that were deleted go.
void writePathAttachments(const Rig& rig, int skin, nlohmann::ordered_json& attachments);

void readPathConstraints(const nlohmann::ordered_json& root, Rig& rig);

// The rig's path constraints by name: new ones are added, removed ones dropped, and the others
// keep the fields the editor does not know.
void writePathConstraints(const Rig& rig, nlohmann::ordered_json& root);

// Numbers every constraint of the file 0, 1, 2, ... in the order they run (the rig's order for
// IK, transform and path constraints, the file's for the others), as Spine's runtimes need: they skip a constraint
// whose order is not below the number of constraints. Call after the constraints are written.
void writeConstraintOrder(const Rig& rig, nlohmann::ordered_json& root);
