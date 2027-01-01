#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Spine 4.3 keeps all constraints in one list and names a few fields differently. Kinetik reads and
// writes the layout of Spine 4.2; these turn a whole document from one layout into the other.

constexpr const char* firstSingleListVersion = "4.3";

// True if `version` ("4.3.07") is of a Spine that keeps its constraints in one list.
bool keepsConstraintsInOneList(const std::string& version);

// Turns a document in the layout of Spine 4.3 into the one of 4.2; any other stays as it is. What
// 4.2 has no field for (mapped properties, a kept volume, sliders) stays in the entries under its 4.3 name.
void toConstraintLists(nlohmann::ordered_json& root);

// Takes out of a document in the layout of Spine 4.2 what only 4.3 can do. Returns a sentence for
// the artist about each thing taken out or changed.
std::vector<std::string> withoutNewerFeatures(nlohmann::ordered_json& root);

// Turns a document in the layout of Spine 4.2 into the one of 4.3.
void toSingleConstraintList(nlohmann::ordered_json& root);
