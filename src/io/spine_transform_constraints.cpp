#include "io/spine_transform_constraints.h"

#include <algorithm>

#include "io/json_fields.h"
#include "io/json_member.h"

namespace
{
using Json = nlohmann::ordered_json;

constexpr const char* listName = "transform";

// A mix written only where it differs from what Spine assumes: 1, or for y the x mix.
void writeMix(Json& out, const char* key, double value, double assumed)
{
   if (value != assumed)
   {
      out[key] = value;
   }
   else
   {
      out.erase(key);
   }
}

// Spine 4.3's list of what drives what, which only such files have.
std::vector<PropertyMapping> readMappings(const Json& constraint)
{
   std::vector<PropertyMapping> mappings;
   for (const auto& [fromName, from] : memberOrEmptyObject(constraint, "properties").items())
   {
      const std::optional<BoneProperty> source = bonePropertyNamed(fromName);
      for (const auto& [toName, to] : memberOrEmptyObject(from, "to").items())
      {
         const std::optional<BoneProperty> driven = bonePropertyNamed(toName);
         if (source && driven)
         {
            mappings.push_back(
               {*source, numberOr(from, "offset", 0), *driven, numberOr(to, "offset", 0), numberOr(to, "max", 1), numberOr(to, "scale", 1)}
            );
         }
      }
   }
   return mappings;
}
}  // namespace

TransformMix readTransformMix(const Json& j)
{
   TransformMix mix;
   mix.rotate = numberOr(j, "mixRotate", numberOr(j, "rotateMix", 1));
   mix.x = numberOr(j, "mixX", numberOr(j, "translateMix", 1));
   mix.y = numberOr(j, "mixY", mix.x);
   mix.scaleX = numberOr(j, "mixScaleX", numberOr(j, "scaleMix", 1));
   mix.scaleY = numberOr(j, "mixScaleY", mix.scaleX);
   mix.shearY = numberOr(j, "mixShearY", numberOr(j, "shearMix", 1));
   return mix;
}

std::vector<double> writeTransformMixKey(Json& key, const TransformMix& mix)
{
   key["mixRotate"] = mix.rotate;
   key["mixX"] = mix.x;
   key["mixY"] = mix.y;
   key["mixScaleX"] = mix.scaleX;
   key["mixScaleY"] = mix.scaleY;
   key["mixShearY"] = mix.shearY;
   return {mix.rotate, mix.x, mix.y, mix.scaleX, mix.scaleY, mix.shearY};
}

void readTransformConstraints(const Json& root, Rig& rig)
{
   const Json constraints = root.value(listName, Json::array());
   for (size_t i = 0; i < constraints.size(); ++i)
   {
      const Json& c = constraints[i];
      TransformConstraintData transform;
      transform.name = c.value("name", "");
      transform.order = c.value("order", static_cast<int>(i));
      for (const auto& b : c.value("bones", Json::array()))
      {
         transform.bones.push_back(rig.findBone(b.get<std::string>()));
      }
      transform.target = rig.findBone(c.value("target", ""));
      transform.isLocal = c.value("local", false);
      transform.isRelative = c.value("relative", false);
      transform.offsetRotation = numberOr(c, "rotation", 0);
      transform.offset = {numberOr(c, "x", 0), numberOr(c, "y", 0)};
      transform.offsetScale = {numberOr(c, "scaleX", 0), numberOr(c, "scaleY", 0)};
      transform.offsetShearY = numberOr(c, "shearY", 0);
      transform.setup = readTransformMix(c);
      transform.mappings = readMappings(c);
      if (!transform.mappings.empty())
      {
         transform.isLocal = c.value("localTarget", false);
         transform.isSourceLocal = c.value("localSource", false);
         transform.isRelative = c.value("additive", false);
         transform.isClamped = c.value("clamp", false);
      }
      const bool isValid =
         (transform.target >= 0) && !transform.bones.empty() && std::ranges::none_of(transform.bones, [](int b) { return b < 0; });
      if (isValid)
      {
         rig.transformConstraints.push_back(std::move(transform));
      }
   }
}

void writeTransformConstraints(const Rig& rig, Json& root)
{
   if (!root.contains(listName) && rig.transformConstraints.empty())
   {
      return;
   }
   const auto original = entriesByName(root.value(listName, Json::array()));
   Json constraints = Json::array();
   for (const TransformConstraintData& transform : rig.transformConstraints)
   {
      Json out = entryNamed(original, transform.name);
      Json bones = Json::array();
      for (int bone : transform.bones)
      {
         bones.push_back(rig.bones[bone].name);
      }
      out["bones"] = bones;
      out["target"] = rig.bones[transform.target].name;
      // The mappings themselves stay as the file has them: nothing in Kinetik changes them.
      if (transform.mappings.empty())
      {
         writeIfChanged(out, "local", transform.isLocal, false);
         writeIfChanged(out, "relative", transform.isRelative, false);
      }
      writeIfChanged(out, "rotation", transform.offsetRotation, 0.0);
      writeIfChanged(out, "x", transform.offset.x, 0.0);
      writeIfChanged(out, "y", transform.offset.y, 0.0);
      writeIfChanged(out, "scaleX", transform.offsetScale.x, 0.0);
      writeIfChanged(out, "scaleY", transform.offsetScale.y, 0.0);
      writeIfChanged(out, "shearY", transform.offsetShearY, 0.0);
      for (const char* legacy : {"rotateMix", "translateMix", "scaleMix", "shearMix"})
      {
         out.erase(legacy);
      }
      const TransformMix& mix = transform.setup;
      writeMix(out, "mixRotate", mix.rotate, 1);
      writeMix(out, "mixX", mix.x, 1);
      writeMix(out, "mixY", mix.y, mix.x);
      writeMix(out, "mixScaleX", mix.scaleX, 1);
      writeMix(out, "mixScaleY", mix.scaleY, mix.scaleX);
      writeMix(out, "mixShearY", mix.shearY, 1);
      constraints.push_back(out);
   }
   if (constraints.empty())
   {
      root.erase(listName);
      return;
   }
   root[listName] = constraints;
}
