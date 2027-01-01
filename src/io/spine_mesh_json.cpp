#include "io/spine_mesh_json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "io/json_member.h"

namespace
{
constexpr std::array regionOnlyFields{"x", "y", "rotation", "scaleX", "scaleY"};
constexpr std::array meshGeometryFields{"uvs", "triangles", "vertices", "hull", "edges"};
constexpr std::array linkFields{"parent", "skin", "slot", "timelines", "deform"};
constexpr double largestWrittenInteger = 1e15;  // whole numbers below this are written without ".0"

bool isOfType(const OrderedJson& attachment, const char* type)
{
   return attachment.value("type", "region") == type;
}

template <typename Fields>
void eraseFields(OrderedJson& out, const Fields& fields)
{
   for (const char* field : fields)
   {
      out.erase(field);
   }
}

double numberAt(const OrderedJson& list, size_t index)
{
   return ((index < list.size()) && list[index].is_number()) ? list[index].get<double>() : 0.0;
}

// Whole numbers as integers, as Spine writes bone indices and most coordinates.
OrderedJson number(double value)
{
   if ((value == std::floor(value)) && (std::abs(value) < largestWrittenInteger))
   {
      return static_cast<std::int64_t>(value);
   }
   return value;
}

}  // namespace

std::vector<std::vector<BoneInfluence>> readInfluences(const OrderedJson& vertices, size_t pointCount, int slotBone)
{
   std::vector<std::vector<BoneInfluence>> influences;
   if (vertices.size() == pointCount * 2)
   {
      // Plain: each point is x, y in the slot bone's space.
      for (size_t i = 0; i < pointCount; ++i)
      {
         influences.push_back({{slotBone, {numberAt(vertices, i * 2), numberAt(vertices, (i * 2) + 1)}, 1.0}});
      }
      return influences;
   }
   // Weighted: per point the bone count, then bone index, x, y and weight for each bone.
   size_t at = 0;
   while ((at < vertices.size()) && (influences.size() < pointCount))
   {
      const int bones = static_cast<int>(numberAt(vertices, at++));
      std::vector<BoneInfluence> point;
      for (int b = 0; b < bones; ++b)
      {
         const int bone = static_cast<int>(numberAt(vertices, at));
         point.push_back({bone, {numberAt(vertices, at + 1), numberAt(vertices, at + 2)}, numberAt(vertices, at + 3)});
         at += 4;
      }
      influences.push_back(std::move(point));
   }
   influences.resize(pointCount, {{slotBone, {}, 1.0}});
   return influences;
}

namespace
{
bool followsOnlyBone(const std::vector<std::vector<BoneInfluence>>& influences, int bone)
{
   return std::ranges::all_of(
      influences,
      [bone](const std::vector<BoneInfluence>& point)
      { return (point.size() == 1) && (point.front().bone == bone) && (point.front().weight == 1.0); }
   );
}

}  // namespace

OrderedJson writtenVertices(const std::vector<std::vector<BoneInfluence>>& influences, int slotBone)
{
   OrderedJson vertices = OrderedJson::array();
   const bool isPlain = followsOnlyBone(influences, slotBone);
   for (const auto& point : influences)
   {
      if (!isPlain)
      {
         vertices.push_back(point.size());
      }
      for (const BoneInfluence& influence : point)
      {
         if (!isPlain)
         {
            vertices.push_back(influence.bone);
         }
         vertices.push_back(number(influence.position.x));
         vertices.push_back(number(influence.position.y));
         if (!isPlain)
         {
            vertices.push_back(number(influence.weight));
         }
      }
   }
   return vertices;
}

namespace
{
void writeGeometry(const Mesh& mesh, int slotBone, OrderedJson& out)
{
   OrderedJson uvs = OrderedJson::array();
   for (const Vec2& uv : mesh.uvs)
   {
      uvs.push_back(number(uv.x));
      uvs.push_back(number(uv.y));
   }
   out["uvs"] = uvs;
   out["triangles"] = mesh.triangles;
   out["vertices"] = writtenVertices(mesh.influences, slotBone);
   out["hull"] = mesh.hullLength;
   if (mesh.edges.empty())
   {
      out.erase("edges");
   }
   else
   {
      out["edges"] = mesh.edges;
   }
}

void writeLink(const MeshLink& link, OrderedJson& out)
{
   out["type"] = "linkedmesh";
   eraseFields(out, regionOnlyFields);
   eraseFields(out, meshGeometryFields);
   out["parent"] = link.parent;
   if (link.skin == defaultSkinName)
   {
      out.erase("skin");
   }
   else
   {
      out["skin"] = link.skin;
   }
   if (link.slot.empty())
   {
      out.erase("slot");
   }
   else
   {
      out["slot"] = link.slot;
   }
   // Spine 4 calls the switch "timelines", Spine 3 "deform"; true is the default.
   const char* deformSwitch = out.contains("deform") ? "deform" : "timelines";
   if (link.usesParentDeforms)
   {
      out.erase(deformSwitch);
   }
   else
   {
      out[deformSwitch] = false;
   }
}
}  // namespace

bool isPictureAttachment(const OrderedJson& attachment)
{
   return isOfType(attachment, "region") || isOfType(attachment, "mesh") || isOfType(attachment, "linkedmesh");
}

void readMesh(const OrderedJson& json, int slotBone, RegionAttachment& attachment)
{
   if (isOfType(json, "linkedmesh"))
   {
      const bool usesParentDeforms = json.value("timelines", json.value("deform", true));
      attachment.link =
         MeshLink{json.value("skin", std::string(defaultSkinName)), json.value("parent", ""), usesParentDeforms, json.value("slot", "")};
      return;
   }
   if (!isOfType(json, "mesh"))
   {
      return;
   }
   const OrderedJson& uvs = memberOrEmptyObject(json, "uvs");
   const size_t pointCount = uvs.size() / 2;
   Mesh mesh;
   for (size_t i = 0; i < pointCount; ++i)
   {
      mesh.uvs.push_back({numberAt(uvs, i * 2), numberAt(uvs, (i * 2) + 1)});
   }
   mesh.influences = readInfluences(json.value("vertices", OrderedJson::array()), pointCount, slotBone);
   for (const auto& index : json.value("triangles", OrderedJson::array()))
   {
      mesh.triangles.push_back(index.get<int>());
   }
   mesh.hullLength = json.value("hull", static_cast<int>(pointCount));
   for (const auto& index : json.value("edges", OrderedJson::array()))
   {
      mesh.edges.push_back(index.get<int>());
   }
   attachment.mesh = std::move(mesh);
}

void writeMeshFields(const RegionAttachment& attachment, int slotBone, OrderedJson& out)
{
   if (attachment.link)
   {
      writeLink(*attachment.link, out);
      return;
   }
   if (attachment.mesh)
   {
      // An unchanged mesh keeps its exact text.
      RegionAttachment written;
      readMesh(out, slotBone, written);
      if (!written.mesh || (*written.mesh != *attachment.mesh))
      {
         writeGeometry(*attachment.mesh, slotBone, out);
      }
      out["type"] = "mesh";
      eraseFields(out, regionOnlyFields);
      eraseFields(out, linkFields);
      return;
   }
   if (!isOfType(out, "region"))
   {
      out.erase("type");
      eraseFields(out, meshGeometryFields);
      eraseFields(out, linkFields);
   }
}
