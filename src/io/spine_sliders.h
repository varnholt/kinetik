#pragma once

#include <functional>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "core/rig.h"

// Sliders in Spine JSON (4.3). Spine counts their time in seconds, Kinetik in frames of the animation
// they play: `frameMsOf` says how long a frame of an animation is.
void readSliders(const nlohmann::ordered_json& root, Rig& rig, const std::function<double(const std::string& animation)>& frameMsOf);

void writeSliders(const Rig& rig, nlohmann::ordered_json& root);
