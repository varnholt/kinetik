#pragma once

#include <vector>

#include <nlohmann/json.hpp>

#include "core/rig.h"

// Spine JSON for transform constraints: the "transform" list of the skeleton and the mixes their
// timeline keys hold.

// The mixes of a constraint or a key; absent ones are 1, and y follows x as in Spine. Spine 4.0's
// rotateMix, translateMix, scaleMix and shearMix are read too.
TransformMix readTransformMix(const nlohmann::ordered_json& j);

// All six mixes of a timeline key, in the order Spine's curves list them.
std::vector<double> writeTransformMixKey(nlohmann::ordered_json& key, const TransformMix& mix);

void readTransformConstraints(const nlohmann::ordered_json& root, Rig& rig);

// The rig's transform constraints by name: new ones are added, removed ones dropped, and the
// others keep the fields the editor does not know.
void writeTransformConstraints(const Rig& rig, nlohmann::ordered_json& root);
