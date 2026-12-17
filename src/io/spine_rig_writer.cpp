#include "io/spine_rig_writer.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "io/spine_json.h"

namespace
{
using Json = nlohmann::ordered_json;

// Values closer than this count as unchanged, so a file keeps its exact text.
constexpr double unchangedTolerance = 1e-6;
constexpr const char* defaultSkinName = "default";
constexpr const char* emptySkeletonImages = "./images/";
constexpr const char* rootBoneName = "root";

void writeNumberIfChanged(Json& out, const char* key, double value, double neutral)
{
   const auto it = out.find(key);
   const double current = ((it != out.end()) && it->is_number()) ? it->get<double>() : neutral;
   if (std::abs(current - value) <= unchangedTolerance)
   {
      return;
   }
   if (std::abs(value - neutral) <= unchangedTolerance)
   {
      out.erase(key);
      return;
   }
   out[key] = value;
}

void writeTextIfChanged(Json& out, const char* key, const std::string& value)
{
   const auto it = out.find(key);
   if ((it == out.end()) || !it->is_string() || (it->get<std::string>() != value))
   {
      out[key] = value;
   }
}

// The entries of a JSON array of named objects, by name.
std::map<std::string, Json> byName(const Json& entries)
{
   std::map<std::string, Json> result;
   if (!entries.is_array())
   {
      return result;
   }
   for (const Json& entry : entries)
   {
      if (entry.is_object() && entry.contains("name") && entry["name"].is_string())
      {
         result[entry["name"].get<std::string>()] = entry;
      }
   }
   return result;
}

Json entryNamed(const std::map<std::string, Json>& originals, const std::string& name)
{
   const auto it = originals.find(name);
   return (it == originals.end()) ? Json{{"name", name}} : it->second;
}

bool isNoScale(const Json& bone)
{
   const std::string transform = bone.value("transform", "normal");
   return (transform == "noScale") || (transform == "noScaleOrReflection");
}

void writeBones(const Rig& rig, Json& root)
{
   const std::map<std::string, Json> originals = byName(root.value("bones", Json::array()));
   Json bones = Json::array();
   for (const BoneData& bone : rig.bones)
   {
      Json out = entryNamed(originals, bone.name);
      if (bone.parent >= 0)
      {
         writeTextIfChanged(out, "parent", rig.bones[bone.parent].name);
      }
      else
      {
         out.erase("parent");
      }
      writeNumberIfChanged(out, "length", bone.length, 0);
      if (!bone.color.empty())
      {
         writeTextIfChanged(out, "color", bone.color);
      }
      const bool isRigNoScale = bone.transform == TransformMode::NoScale;
      if (isRigNoScale != isNoScale(out))
      {
         out["transform"] = isRigNoScale ? "noScale" : "normal";
      }
      bones.push_back(out);
   }
   root["bones"] = bones;
}

void writeSlots(const Rig& rig, Json& root)
{
   if (!root.contains("slots") && rig.slots.empty())
   {
      return;
   }
   const std::map<std::string, Json> originals = byName(root.value("slots", Json::array()));
   Json slots = Json::array();
   for (const SlotData& slot : rig.slots)
   {
      Json out = entryNamed(originals, slot.name);
      writeTextIfChanged(out, "bone", rig.bones[slot.bone].name);
      if (slot.setupAttachment)
      {
         writeTextIfChanged(out, "attachment", *slot.setupAttachment);
      }
      else if (out.contains("attachment") && out["attachment"].is_string())
      {
         out.erase("attachment");
      }
      slots.push_back(out);
   }
   root["slots"] = slots;
}

// The default skin's attachments by slot: `skins` is a list of named skins since Spine 4 and an
// object of skins before. Created when missing.
Json& defaultSkinAttachments(Json& root)
{
   if (!root.contains("skins"))
   {
      root["skins"] = Json::array();
   }
   Json& skins = root["skins"];
   if (skins.is_object())
   {
      if (!skins.contains(defaultSkinName))
      {
         skins[defaultSkinName] = Json::object();
      }
      return skins[defaultSkinName];
   }
   for (Json& skin : skins)
   {
      if (skin.value("name", "") == defaultSkinName)
      {
         if (!skin.contains("attachments"))
         {
            skin["attachments"] = Json::object();
         }
         return skin["attachments"];
      }
   }
   skins.push_back(Json{{"name", defaultSkinName}, {"attachments", Json::object()}});
   return skins.back()["attachments"];
}

bool isRegion(const Json& attachment)
{
   return attachment.value("type", "region") == "region";
}

void writeRegion(const RegionAttachment& region, Json& out)
{
   if (region.path.empty())
   {
      out.erase("path");
   }
   else
   {
      writeTextIfChanged(out, "path", region.path);
   }
   writeNumberIfChanged(out, "x", region.position.x, 0);
   writeNumberIfChanged(out, "y", region.position.y, 0);
   writeNumberIfChanged(out, "rotation", region.rotation, 0);
   writeNumberIfChanged(out, "scaleX", region.scale.x, 1);
   writeNumberIfChanged(out, "scaleY", region.scale.y, 1);
   writeNumberIfChanged(out, "width", region.width, 0);
   writeNumberIfChanged(out, "height", region.height, 0);
}

// The images of a slot: its region attachments from the rig, plus any other kind of attachment
// (meshes, paths) the file had, which the rig does not hold.
Json slotAttachments(const SlotData& slot, const Json& original)
{
   Json out = Json::object();
   for (const auto& [name, attachment] : original.items())
   {
      if (!isRegion(attachment) || (slot.attachments.end() != std::ranges::find(slot.attachments, name, &RegionAttachment::name)))
      {
         out[name] = attachment;
      }
   }
   for (const RegionAttachment& region : slot.attachments)
   {
      Json entry = out.value(region.name, Json::object());
      writeRegion(region, entry);
      out[region.name] = entry;
   }
   return out;
}

void writeDefaultSkin(const Rig& rig, Json& root)
{
   if (!root.contains("skins") && rig.slots.empty())
   {
      return;
   }
   Json& attachments = defaultSkinAttachments(root);
   // The file's order first, then the new parts.
   std::vector<std::string> order;
   for (const auto& [slotName, entries] : attachments.items())
   {
      if (rig.findSlot(slotName) >= 0)
      {
         order.push_back(slotName);
      }
   }
   for (const SlotData& slot : rig.slots)
   {
      if (std::ranges::find(order, slot.name) == order.end())
      {
         order.push_back(slot.name);
      }
   }
   Json written = Json::object();
   for (const std::string& slotName : order)
   {
      const Json entries = slotAttachments(rig.slots[rig.findSlot(slotName)], attachments.value(slotName, Json::object()));
      if (!entries.empty())
      {
         written[slotName] = entries;
      }
   }
   attachments = written;
}

void writeIkConstraints(const Rig& rig, Json& root)
{
   if (!root.contains("ik") && rig.ikConstraints.empty())
   {
      return;
   }
   const std::map<std::string, Json> originals = byName(root.value("ik", Json::array()));
   Json constraints = Json::array();
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const IkConstraintData& ik = rig.ikConstraints[i];
      Json out = entryNamed(originals, ik.name);
      if (!out.contains("order"))
      {
         out["order"] = i;
      }
      Json bones = Json::array();
      for (int bone : ik.bones)
      {
         bones.push_back(rig.bones[bone].name);
      }
      if (out.value("bones", Json::array()) != bones)
      {
         out["bones"] = bones;
      }
      writeTextIfChanged(out, "target", rig.bones[ik.target].name);
      constraints.push_back(out);
   }
   root["ik"] = constraints;
}
}  // namespace

void writeRigStructure(const Rig& rig, Json& root)
{
   writeBones(rig, root);
   writeSlots(rig, root);
   writeDefaultSkin(rig, root);
   writeIkConstraints(rig, root);
}

bool saveEmptySkeleton(const std::filesystem::path& path)
{
   std::error_code error;
   std::filesystem::create_directories(path.parent_path() / emptySkeletonImages, error);
   if (error)
   {
      return false;
   }
   SpineDocument document;
   BoneData root;
   root.name = rootBoneName;
   document.rig.bones.push_back(root);
   document.original = Json{{"skeleton", {{"images", emptySkeletonImages}}}};
   return saveSpineJson(document, path);
}
