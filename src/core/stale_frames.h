#pragma once

#include <optional>
#include <vector>

#include "core/pose.h"

// The frames whose picture, drawn from the poses in `drawnFrom`, no longer shows the poses in
// `current`: their pose changed, or they have no picture yet (an empty entry, or none at all).
std::vector<int> staleFrames(const std::vector<std::optional<Pose>>& drawnFrom, const std::vector<Pose>& current);
