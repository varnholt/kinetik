#include "io/spine_paths.h"

#include <algorithm>
#include <array>
#include <tuple>
#include <utility>

#include "io/json_fields.h"

namespace
{
using Json = nlohmann::ordered_json;

constexpr const char* pathType = "path";
constexpr int floatsPerBinding = 4;  // bone, x, y, weight

// Spine's names of the path constraint modes, in the order of the enums.
constexpr std::array<const char*, 2> positionModeNames{"fixed", "percent"};
constexpr std::array<const char*, 4> spacingModeNames{"length", "fixed", "percent", "proportional"};
constexpr std::array<const char*, 3> rotateModeNames{"tangent", "chain", "chainScale"};

// The constraint lists of a Spine file in the order Spine sorts constraints of equal order.
constexpr std::array<const char*, 5> constraintLists{"ik", "transform", "path", "physics", "slider"};

template <typename Mode, size_t count>
Mode modeNamed(const Json& j, const char* key, Mode fallback, const std::array<const char*, count>& names)
{
   const std::string name = j.value(key, std::string());
   const auto it = std::ranges::find(names, name);
   return (it == names.end()) ? fallback : static_cast<Mode>(it - names.begin());
}

template <typename Mode, size_t count>
std::string modeName(Mode mode, const std::array<const char*, count>& names)
{
   return names[static_cast<size_t>(mode)];
}

// Spine lists plain vertices as x, y pairs and bound ones as, per vertex, the number of bones
// followed by bone, x, y and weight for each.
std::vector<PathVertex> readVertices(const Json& vertices, size_t count)
{
   std::vector<PathVertex> result;
   if (vertices.size() == count * 2)
   {
      for (size_t i = 0; i < count; ++i)
      {
         result.push_back({{vertices[i * 2].get<double>(), vertices[i * 2 + 1].get<double>()}, {}});
      }
      return result;
   }
   size_t at = 0;
   while ((result.size() < count) && (at < vertices.size()))
   {
      const size_t bones = vertices[at++].get<size_t>();
      if (at + bones * floatsPerBinding > vertices.size())
      {
         return {};
      }
      PathVertex vertex;
      for (size_t b = 0; b < bones; ++b, at += floatsPerBinding)
      {
         vertex.bindings.push_back(
            {vertices[at].get<int>(), {vertices[at + 1].get<double>(), vertices[at + 2].get<double>()}, vertices[at + 3].get<double>()}
         );
      }
      result.push_back(std::move(vertex));
   }
   return (result.size() == count) ? result : std::vector<PathVertex>{};
}

bool hasBoundVertices(const PathAttachment& path)
{
   return std::ranges::any_of(path.vertices, [](const PathVertex& v) { return !v.bindings.empty(); });
}

// Spine needs all vertices of a path plain or all bound; a plain one among bound ones is bound
// fully to the slot's bone, which is where it sits anyway.
Json writeVertices(const PathAttachment& path, int slotBone)
{
   Json out = Json::array();
   if (!hasBoundVertices(path))
   {
      for (const PathVertex& v : path.vertices)
      {
         out.push_back(v.position.x);
         out.push_back(v.position.y);
      }
      return out;
   }
   for (const PathVertex& v : path.vertices)
   {
      const std::vector<VertexBinding> bindings = v.bindings.empty() ? std::vector<VertexBinding>{{slotBone, v.position, 1.0}} : v.bindings;
      out.push_back(bindings.size());
      for (const VertexBinding& b : bindings)
      {
         out.push_back(b.bone);
         out.push_back(b.position.x);
         out.push_back(b.position.y);
         out.push_back(b.weight);
      }
   }
   return out;
}

PathAttachment readPath(const std::string& name, const Json& a)
{
   PathAttachment path;
   path.name = name;
   path.closed = a.value("closed", false);
   path.constantSpeed = a.value("constantSpeed", true);
   path.color = a.value("color", std::string());
   const size_t count = a.value("vertexCount", static_cast<size_t>(0));
   path.vertices = readVertices(a.value("vertices", Json::array()), count);
   for (const auto& length : a.value("lengths", Json::array()))
   {
      path.lengths.push_back(length.get<double>());
   }
   return path;
}

PathValue readPathValue(const Json& c)
{
   PathValue value;
   value.position = numberOr(c, "position", 0);
   value.spacing = numberOr(c, "spacing", 0);
   // Spine 3.8 had one mix for rotation and one for moving.
   value.mix.rotate = numberOr(c, "mixRotate", numberOr(c, "rotateMix", 1));
   value.mix.x = numberOr(c, "mixX", numberOr(c, "translateMix", 1));
   value.mix.y = numberOr(c, "mixY", value.mix.x);
   return value;
}

// The order a constraint entry of the file runs at; entries without one keep their place.
int orderOf(const Json& entry, size_t index)
{
   return entry.value("order", static_cast<int>(index));
}
}  // namespace

void readPathAttachments(const Json& attachments, const Rig& rig, const std::function<void(int, PathAttachment)>& add)
{
   for (const auto& [slotName, entries] : attachments.items())
   {
      const int slot = rig.findSlot(slotName);
      if (slot < 0)
      {
         continue;
      }
      for (const auto& [name, a] : entries.items())
      {
         if (a.value("type", "") != pathType)
         {
            continue;
         }
         PathAttachment path = readPath(name, a);
         if (path.pointCount() > 0)
         {
            add(slot, std::move(path));
         }
      }
   }
}

void writePathAttachments(const Rig& rig, int skin, Json& attachments)
{
   const bool isOtherSkin = (skin >= 0) && (skin < static_cast<int>(rig.skins.size()));
   auto pathOf = [&](int slot, const std::string& name)
   { return isOtherSkin ? rig.skins[skin].findPath(slot, name) : rig.findPath(slot, name); };
   for (auto& [slotName, entries] : attachments.items())
   {
      const int slot = rig.findSlot(slotName);
      std::vector<std::string> deleted;
      for (const auto& [name, a] : entries.items())
      {
         if ((a.value("type", "") == pathType) && (pathOf(slot, name) == nullptr))
         {
            deleted.push_back(name);
         }
      }
      for (const std::string& name : deleted)
      {
         entries.erase(name);
      }
   }
   auto write = [&](int slot, const PathAttachment& path)
   {
      Json& out = attachments[rig.slots[slot].name][path.name];
      out["type"] = pathType;
      writeIfChanged(out, "closed", path.closed, false);
      writeIfChanged(out, "constantSpeed", path.constantSpeed, true);
      out["lengths"] = path.lengths;
      out["vertexCount"] = path.vertices.size();
      out["vertices"] = writeVertices(path, rig.slots[slot].bone);
      writeIfChanged(out, "color", path.color, std::string());
   };
   if (isOtherSkin)
   {
      for (const SkinPath& entry : rig.skins[skin].paths)
      {
         write(entry.slot, entry.path);
      }
      return;
   }
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      for (const PathAttachment& path : rig.slots[slot].paths)
      {
         write(static_cast<int>(slot), path);
      }
   }
}

void readPathConstraints(const Json& root, Rig& rig)
{
   const Json constraints = root.value("path", Json::array());
   for (size_t i = 0; i < constraints.size(); ++i)
   {
      const Json& c = constraints[i];
      PathConstraintData path;
      path.name = c.value("name", "");
      path.order = orderOf(c, i);
      for (const auto& b : c.value("bones", Json::array()))
      {
         path.bones.push_back(rig.findBone(b.get<std::string>()));
      }
      path.target = rig.findSlot(c.value("target", ""));
      path.positionMode = modeNamed(c, "positionMode", PathPositionMode::Percent, positionModeNames);
      path.spacingMode = modeNamed(c, "spacingMode", PathSpacingMode::Length, spacingModeNames);
      path.rotateMode = modeNamed(c, "rotateMode", PathRotateMode::Tangent, rotateModeNames);
      path.offsetRotation = numberOr(c, "rotation", 0);
      path.setup = readPathValue(c);
      const bool isValid = (path.target >= 0) && !path.bones.empty() && std::ranges::none_of(path.bones, [](int b) { return b < 0; });
      if (isValid)
      {
         rig.pathConstraints.push_back(std::move(path));
      }
   }
}

void writePathConstraints(const Rig& rig, Json& root)
{
   if (!root.contains("path") && rig.pathConstraints.empty())
   {
      return;
   }
   const auto original = entriesByName(root.value("path", Json::array()));
   const PathConstraintData neutral;
   Json constraints = Json::array();
   for (const PathConstraintData& path : rig.pathConstraints)
   {
      Json out = entryNamed(original, path.name);
      Json bones = Json::array();
      for (int bone : path.bones)
      {
         bones.push_back(rig.bones[bone].name);
      }
      out["bones"] = bones;
      out["target"] = rig.slots[path.target].name;
      writeIfChanged(
         out, "positionMode", modeName(path.positionMode, positionModeNames), modeName(neutral.positionMode, positionModeNames)
      );
      writeIfChanged(out, "spacingMode", modeName(path.spacingMode, spacingModeNames), modeName(neutral.spacingMode, spacingModeNames));
      writeIfChanged(out, "rotateMode", modeName(path.rotateMode, rotateModeNames), modeName(neutral.rotateMode, rotateModeNames));
      writeIfChanged(out, "rotation", path.offsetRotation, 0.0);
      writeIfChanged(out, "position", path.setup.position, 0.0);
      writeIfChanged(out, "spacing", path.setup.spacing, 0.0);
      for (const char* legacy : {"rotateMix", "translateMix"})
      {
         out.erase(legacy);
      }
      writeIfChanged(out, "mixRotate", path.setup.mix.rotate, 1.0);
      writeIfChanged(out, "mixX", path.setup.mix.x, 1.0);
      if (path.setup.mix.y != path.setup.mix.x)
      {
         out["mixY"] = path.setup.mix.y;
      }
      else
      {
         out.erase("mixY");
      }
      constraints.push_back(out);
   }
   if (constraints.empty())
   {
      root.erase("path");
      return;
   }
   root["path"] = constraints;
}

void writeConstraintOrder(const Rig& rig, Json& root)
{
   struct Entry
   {
      int order = 0;
      size_t list = 0;
      size_t index = 0;
   };
   std::vector<Entry> entries;
   for (size_t list = 0; list < constraintLists.size(); ++list)
   {
      const char* name = constraintLists[list];
      if (!root.contains(name) || !root[name].is_array())
      {
         continue;
      }
      const Json& constraints = root[name];
      for (size_t i = 0; i < constraints.size(); ++i)
      {
         int order = orderOf(constraints[i], i);
         if ((name == std::string("ik")) && (i < rig.ikConstraints.size()))
         {
            order = rig.ikConstraints[i].order;
         }
         else if ((name == std::string(pathType)) && (i < rig.pathConstraints.size()))
         {
            order = rig.pathConstraints[i].order;
         }
         else if ((name == std::string("transform")) && (i < rig.transformConstraints.size()))
         {
            order = rig.transformConstraints[i].order;
         }
         else if ((name == std::string("physics")) && (i < rig.physicsConstraints.size()))
         {
            order = rig.physicsConstraints[i].order;
         }
         else if ((name == std::string("slider")) && (i < rig.sliders.size()))
         {
            order = rig.sliders[i].order;
         }
         entries.push_back({order, list, i});
      }
   }
   std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) { return std::tie(a.order, a.list) < std::tie(b.order, b.list); });
   for (size_t i = 0; i < entries.size(); ++i)
   {
      root[constraintLists[entries[i].list]][entries[i].index]["order"] = i;
   }
}
