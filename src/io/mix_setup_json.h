#pragma once

#include <vector>

#include <nlohmann/json.hpp>

#include "core/animation.h"
#include "core/animation_mixer.h"

// The mix preview's setups in the project file. Animations are stored by name, so the mixes
// survive animations being added or reordered in the Spine file; steps whose animation is gone
// are left out on loading.
nlohmann::ordered_json mixSetupsToJson(const std::vector<MixSetup>& mixes, const std::vector<Animation>& animations);
std::vector<MixSetup> mixSetupsFromJson(const nlohmann::ordered_json& json, const std::vector<Animation>& animations);
