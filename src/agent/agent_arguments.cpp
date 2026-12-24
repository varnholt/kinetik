#include "agent/agent_arguments.h"

#include <cmath>

#include "editor/editor.h"

namespace
{
constexpr double readableSteps = 100;  // per unit

// "no bone 'x'; the bones are: a, b, c", so the agent can pick a real one.
[[noreturn]] void throwUnknown(const std::string& kind, const std::string& name, const std::vector<std::string>& known)
{
   std::string message = "no " + kind + " '" + name + "'";
   message += known.empty() ? "; there are none yet" : "; there are: ";
   for (size_t i = 0; i < known.size(); ++i)
   {
      message += ((i == 0) ? "" : ", ") + known[i];
   }
   throw ToolError(message);
}

template <typename Item>
int indexNamed(const std::vector<Item>& items, const std::string& kind, const std::string& name)
{
   std::vector<std::string> names;
   for (size_t i = 0; i < items.size(); ++i)
   {
      if (items[i].name == name)
      {
         return static_cast<int>(i);
      }
      names.push_back(items[i].name);
   }
   throwUnknown(kind, name, names);
}

Json typedProperty(const char* type, const std::string& description)
{
   return {{"type", type}, {"description", description}};
}
}  // namespace

Project& openProject(Editor& editor)
{
   if (!editor.hasProject())
   {
      throw ToolError("no character is open: call open_project or new_character first");
   }
   return editor.project();
}

int boneNamed(const Rig& rig, const std::string& name)
{
   return indexNamed(rig.bones, "bone", name);
}

int partNamed(const Rig& rig, const std::string& name)
{
   return indexNamed(rig.slots, "part", name);
}

int ikNamed(const Rig& rig, const std::string& name)
{
   return indexNamed(rig.ikConstraints, "IK constraint", name);
}

int animationNamed(const Project& project, const std::string& name)
{
   return indexNamed(project.spine.animations, "animation", name);
}

int skinNamed(const Rig& rig, const std::string& name)
{
   if (const std::optional<int> skin = rig.findSkin(name))
   {
      return *skin;
   }
   std::vector<std::string> names{defaultSkinName};
   for (const Skin& skin : rig.skins)
   {
      names.push_back(skin.name);
   }
   throwUnknown("skin", name, names);
}

Vec2 pointFrom(const Json& value)
{
   if (!value.is_array() || (value.size() != 2) || !value[0].is_number() || !value[1].is_number())
   {
      throw ToolError("a point is given as [x, y], got " + value.dump());
   }
   return {value[0].get<double>(), value[1].get<double>()};
}

double readable(double value)
{
   const double rounded = std::round(value * readableSteps) / readableSteps;
   return (rounded == 0.0) ? 0.0 : rounded;  // no -0
}

Json readablePoint(Vec2 point)
{
   return {readable(point.x), readable(point.y)};
}

Json objectSchema(Json properties, std::initializer_list<const char*> required)
{
   Json schema{{"type", "object"}, {"properties", std::move(properties)}};
   if (required.size() > 0)
   {
      schema["required"] = Json::array();
      for (const char* name : required)
      {
         schema["required"].push_back(name);
      }
   }
   return schema;
}

Json stringProperty(const std::string& description)
{
   return typedProperty("string", description);
}

Json integerProperty(const std::string& description)
{
   return typedProperty("integer", description);
}

Json numberProperty(const std::string& description)
{
   return typedProperty("number", description);
}

Json booleanProperty(const std::string& description)
{
   return typedProperty("boolean", description);
}

Json pointProperty(const std::string& description)
{
   return {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", 2}, {"maxItems", 2}, {"description", description}};
}

Json stringListProperty(const std::string& description)
{
   return {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", description}};
}

TransformMix transformMixFrom(TransformMix mix, const Json& values)
{
   mix.rotate = values.value("rotate", mix.rotate);
   mix.x = values.value("x", mix.x);
   mix.y = values.value("y", mix.y);
   mix.scaleX = values.value("scale_x", mix.scaleX);
   mix.scaleY = values.value("scale_y", mix.scaleY);
   mix.shearY = values.value("shear", mix.shearY);
   return mix;
}