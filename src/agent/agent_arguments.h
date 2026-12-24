#pragma once

#include <initializer_list>
#include <string>

#include "agent/agent_tools.h"
#include "core/affine.h"
#include "core/project.h"

class Editor;

// Reading the arguments of agent tools: things are named as the artist sees them (bones, parts,
// animations), and a wrong name answers with the names there are. Throws ToolError.

// The editor's project; a ToolError when none is open.
Project& openProject(Editor& editor);

int boneNamed(const Rig& rig, const std::string& name);
int partNamed(const Rig& rig, const std::string& name);
int ikNamed(const Rig& rig, const std::string& name);
int animationNamed(const Project& project, const std::string& name);
int skinNamed(const Rig& rig, const std::string& name);

// A point given as [x, y].
Vec2 pointFrom(const Json& value);

// `mix` with the shares `values` gives (rotate, x, y, scale_x, scale_y, shear; 0 to 1 each).
TransformMix transformMixFrom(TransformMix mix, const Json& values);

// Numbers as agents read them: to a hundredth, so 21.999999999999996 reads 22.
double readable(double value);
Json readablePoint(Vec2 point);

// The JSON schema of a tool's arguments: an object with these properties, some of them required.
Json objectSchema(Json properties, std::initializer_list<const char*> required = {});

// Schemas of single properties, with what they mean.
Json stringProperty(const std::string& description);
Json integerProperty(const std::string& description);
Json numberProperty(const std::string& description);
Json booleanProperty(const std::string& description);
Json pointProperty(const std::string& description);
Json stringListProperty(const std::string& description);

// Rig space, as the tools describe it to agents.
inline constexpr const char* rigSpaceNote =
   "Positions are in rig space: x to the right, y up, the root bone at (0, 0), in large-art pixels.";
