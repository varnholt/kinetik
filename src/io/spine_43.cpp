#include "io/spine_43.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "io/json_fields.h"
#include "io/json_member.h"

namespace
{
using Json = nlohmann::ordered_json;

constexpr const char* singleList = "constraints";
constexpr std::array<const char*, 5> constraintKinds{"ik", "transform", "path", "physics", "slider"};
constexpr const char* uniformWidth = "uniform";
constexpr size_t handlesPerChannel = 4;

// What a transform constraint copies: the 4.3 name of the property and the field of its mix.
struct CopiedProperty
{
   const char* name;
   const char* mix;
};

constexpr std::array<CopiedProperty, 6> copiedProperties{{
   {"rotate", "mixRotate"},
   {"x", "mixX"},
   {"y", "mixY"},
   {"scaleX", "mixScaleX"},
   {"scaleY", "mixScaleY"},
   {"shearY", "mixShearY"},
}};
constexpr size_t xProperty = 1;
constexpr size_t yProperty = 2;
constexpr size_t scaleXProperty = 3;
constexpr size_t scaleYProperty = 4;

using PropertySet = std::array<bool, copiedProperties.size()>;
using Mixes = std::array<double, copiedProperties.size()>;

// Gives a field another name, at the same place in the entry.
void renameField(Json& entry, std::string_view from, const char* to)
{
   if (!entry.contains(from))
   {
      return;
   }
   Json renamed = Json::object();
   for (const auto& [name, value] : entry.items())
   {
      renamed[(name == from) ? std::string(to) : name] = value;
   }
   entry = std::move(renamed);
}

// The mixes of a transform constraint or of one of its keys. Spine 4.2 takes an absent y for the
// value of x in scale too, in 4.3 only the setup does.
Mixes mixesOf(const Json& entry, bool scaleYFollowsX)
{
   Mixes mixes{};
   for (size_t p = 0; p < copiedProperties.size(); ++p)
   {
      const bool followsX = (p == yProperty) || ((p == scaleYProperty) && scaleYFollowsX);
      const double absent = followsX ? mixes[(p == yProperty) ? xProperty : scaleXProperty] : 1.0;
      mixes[p] = numberOr(entry, copiedProperties[p].mix, absent);
   }
   return mixes;
}

// Writes every mix, so a reader of either version sees the same numbers.
void writeMixes(Json& entry, const Mixes& mixes)
{
   for (size_t p = 0; p < copiedProperties.size(); ++p)
   {
      entry[copiedProperties[p].mix] = mixes[p];
   }
}

// The properties a 4.3 transform constraint copies one to one in the world (x to x, unscaled and
// unlimited), which 4.2 can do as well. Empty when it does anything else: then only the 4.3
// fields describe it.
std::optional<PropertySet> plainlyCopied(const Json& constraint)
{
   if (constraint.value("clamp", false) || constraint.value("localSource", false) || constraint.value("localTarget", false))
   {
      return std::nullopt;
   }
   PropertySet copied{};
   for (const auto& [fromName, from] : memberOrEmptyObject(constraint, "properties").items())
   {
      const Json& targets = memberOrEmptyObject(from, "to");
      if (targets.empty())
      {
         continue;
      }
      const auto property = std::ranges::find(copiedProperties, std::string_view(fromName), &CopiedProperty::name);
      const bool isOneToOne = (property != copiedProperties.end()) && (targets.size() == 1) && targets.contains(fromName) &&
                              (numberOr(from, "offset", 0) == 0) && (numberOr(targets[fromName], "offset", 0) == 0) &&
                              (numberOr(targets[fromName], "scale", 1) == 1);
      if (!isOneToOne)
      {
         return std::nullopt;
      }
      copied[static_cast<size_t>(property - copiedProperties.begin())] = true;
   }
   return copied;
}

Mixes onlyOf(Mixes mixes, const PropertySet& copied)
{
   for (size_t p = 0; p < mixes.size(); ++p)
   {
      mixes[p] = copied[p] ? mixes[p] : 0.0;
   }
   return mixes;
}

// Bezier handles hold absolute values: the ones of a mix that is always 0 now have to be 0 too.
void flattenCurve(Json& key, const PropertySet& copied)
{
   if (!key.contains("curve") || !key["curve"].is_array())
   {
      return;
   }
   Json& curve = key["curve"];
   for (size_t p = 0; p < copied.size(); ++p)
   {
      const size_t at = p * handlesPerChannel;
      if (!copied[p] && ((at + handlesPerChannel) <= curve.size()))
      {
         curve[at + 1] = 0;
         curve[at + 3] = 0;
      }
   }
}

// Calls `visit(keys)` for the keys of transform constraint `name` in every animation.
template <typename Visit>
void forEachTransformKeys(Json& root, const std::string& name, Visit&& visit)
{
   if (!root.contains("animations"))
   {
      return;
   }
   for (auto& [animationName, animation] : root["animations"].items())
   {
      if (animation.contains("transform") && animation["transform"].contains(name))
      {
         visit(animation["transform"][name]);
      }
   }
}

// A 4.3 transform constraint as 4.2 lists it; one that maps properties freely keeps its 4.3 fields.
void readTransform(Json& root, Json& constraint)
{
   renameField(constraint, "source", "target");
   const std::optional<PropertySet> plain = plainlyCopied(constraint);
   PropertySet copied{};
   copied.fill(true);
   if (plain)
   {
      copied = *plain;
      for (const char* field : {"properties", "localSource", "localTarget", "clamp"})
      {
         constraint.erase(field);
      }
      renameField(constraint, "additive", "relative");
   }
   writeMixes(constraint, onlyOf(mixesOf(constraint, true), copied));
   forEachTransformKeys(
      root,
      constraint.value("name", ""),
      [&copied](Json& keys)
      {
         for (Json& key : keys)
         {
            writeMixes(key, onlyOf(mixesOf(key, false), copied));
            flattenCurve(key, copied);
         }
      }
   );
}

// A 4.2 transform constraint as 4.3 lists it: what it takes becomes a list of properties.
void writeTransform(Json& root, Json& constraint)
{
   renameField(constraint, "target", "source");
   const Mixes setup = mixesOf(constraint, true);
   writeMixes(constraint, setup);
   if (constraint.contains("properties"))
   {
      return;
   }
   PropertySet copied{};
   const auto take = [&copied](const Mixes& mixes)
   {
      for (size_t p = 0; p < mixes.size(); ++p)
      {
         copied[p] = copied[p] || (mixes[p] != 0);
      }
   };
   take(setup);
   forEachTransformKeys(
      root,
      constraint.value("name", ""),
      [&take](Json& keys)
      {
         for (Json& key : keys)
         {
            const Mixes mixes = mixesOf(key, true);
            writeMixes(key, mixes);
            take(mixes);
         }
      }
   );
   Json properties = Json::object();
   for (size_t p = 0; p < copiedProperties.size(); ++p)
   {
      if (copied[p])
      {
         properties[copiedProperties[p].name] = {{"to", {{copiedProperties[p].name, Json::object()}}}};
      }
      else
      {
         constraint.erase(copiedProperties[p].mix);
      }
   }
   constraint["properties"] = properties;
   if (constraint.value("local", false))
   {
      constraint["localSource"] = true;
      constraint["localTarget"] = true;
   }
   constraint.erase("local");
   renameField(constraint, "relative", "additive");
}

// 4.3 says how a stretched limb's width follows; 4.2 knows only "as much as the length".
void readIkWidth(Json& constraint)
{
   if (constraint.value("scaleY", "") == uniformWidth)
   {
      constraint.erase("scaleY");
      constraint["uniform"] = true;
   }
}

void writeIkWidth(Json& constraint)
{
   if (constraint.value("uniform", false))
   {
      constraint["scaleY"] = uniformWidth;
   }
   constraint.erase("uniform");
}

// Calls `visit(attachment)` for every attachment of every skin.
template <typename Visit>
void forEachAttachment(Json& root, Visit&& visit)
{
   if (!root.contains("skins") || !root["skins"].is_array())
   {
      return;
   }
   for (Json& skin : root["skins"])
   {
      if (!skin.contains("attachments"))
      {
         continue;
      }
      for (auto& [slot, attachments] : skin["attachments"].items())
      {
         for (auto& [name, attachment] : attachments.items())
         {
            visit(attachment);
         }
      }
   }
}

void readLinkedMesh(Json& attachment)
{
   if (attachment.contains("source"))
   {
      attachment["type"] = "linkedmesh";
      renameField(attachment, "source", "parent");
   }
}

void writeLinkedMesh(Json& attachment)
{
   if (attachment.value("type", "") == "linkedmesh")
   {
      renameField(attachment, "parent", "source");
   }
}

using SlotNames = std::vector<std::string>;

// `names` as a draw order key with these offsets has them: each listed slot moves by its offset, the
// others fill the free places in their order.
SlotNames reordered(const SlotNames& names, const Json& offsets)
{
   std::vector<std::optional<std::string>> places(names.size());
   std::set<std::string> moved;
   for (const Json& entry : offsets)
   {
      const std::string slot = entry.value("slot", "");
      const auto at = std::ranges::find(names, slot);
      const long long place = (at - names.begin()) + entry.value("offset", 0LL);
      if ((at != names.end()) && (place >= 0) && (place < static_cast<long long>(names.size())) && !places[static_cast<size_t>(place)])
      {
         places[static_cast<size_t>(place)] = slot;
         moved.insert(slot);
      }
   }
   SlotNames result;
   auto next = names.begin();
   for (const std::optional<std::string>& place : places)
   {
      if (place)
      {
         result.push_back(*place);
         continue;
      }
      next = std::find_if(next, names.end(), [&moved](const std::string& name) { return !moved.contains(name); });
      result.push_back((next != names.end()) ? *next++ : std::string());
   }
   return result;
}

// The offsets of a draw order key that gives `order`, in the order of `setup`, as Spine lists them.
Json offsetsTo(const SlotNames& order, const SlotNames& setup)
{
   Json offsets = Json::array();
   for (size_t i = 0; i < setup.size(); ++i)
   {
      const long long place = std::ranges::find(order, setup[i]) - order.begin();
      offsets.push_back({{"slot", setup[i]}, {"offset", place - static_cast<long long>(i)}});
   }
   return offsets;
}

// The last of `keys` at or before `time`, or null.
const Json* keyInEffect(const Json& keys, double time)
{
   const Json* found = nullptr;
   for (const Json& key : keys)
   {
      if (numberOr(key, "time", 0) <= time)
      {
         found = &key;
      }
   }
   return found;
}

// Spine 4.3 can key the order of one folder's parts on its own. Kinetik keys all parts at once: on
// every key of a folder or of the whole order it gets a key with the order they give together.
void mergeDrawOrderFolders(Json& animation, const SlotNames& setup)
{
   if (!animation.contains("drawOrderFolder"))
   {
      return;
   }
   const Json folders = animation["drawOrderFolder"];
   const Json whole = animation.value("drawOrder", Json::array());
   std::set<double> times;
   const auto addTimes = [&times](const Json& keys)
   {
      for (const Json& key : keys)
      {
         times.insert(numberOr(key, "time", 0));
      }
   };
   addTimes(whole);
   for (const Json& folder : folders)
   {
      addTimes(folder.value("keys", Json::array()));
   }
   Json merged = Json::array();
   for (double time : times)
   {
      const Json* wholeKey = keyInEffect(whole, time);
      SlotNames order = (wholeKey != nullptr) ? reordered(setup, wholeKey->value("offsets", Json::array())) : setup;
      for (const Json& folder : folders)
      {
         const Json keys = folder.value("keys", Json::array());
         const Json* key = keyInEffect(keys, time);
         if (key == nullptr)
         {
            continue;
         }
         const SlotNames members = folder.value("slots", SlotNames{});
         const SlotNames inFolder = reordered(members, key->value("offsets", Json::array()));
         size_t next = 0;
         for (std::string& slot : order)
         {
            if (std::ranges::find(members, slot) != members.end())
            {
               slot = inFolder[next++];
            }
         }
      }
      Json key = Json::object();
      if (time != 0)
      {
         key["time"] = time;
      }
      if (order != setup)
      {
         key["offsets"] = offsetsTo(order, setup);
      }
      merged.push_back(std::move(key));
   }
   animation.erase("drawOrderFolder");
   animation["drawOrder"] = merged;
}

// Takes constraint `name` of `kind` out of the animations and skins that mention it.
void forgetConstraint(Json& root, const char* kind, const std::string& name)
{
   if (root.contains("animations"))
   {
      for (auto& [animationName, animation] : root["animations"].items())
      {
         if (animation.contains(kind))
         {
            animation[kind].erase(name);
         }
      }
   }
   if (root.contains("skins") && root["skins"].is_array())
   {
      for (Json& skin : root["skins"])
      {
         if (skin.contains(kind))
         {
            Json& names = skin[kind];
            names.erase(std::remove(names.begin(), names.end(), Json(name)), names.end());
         }
      }
   }
}
}  // namespace

std::vector<std::string> withoutNewerFeatures(Json& root)
{
   std::vector<std::string> notes;
   const auto takeOut = [&](const char* kind, const auto& isNewer, const std::string& why)
   {
      Json kept = Json::array();
      for (const Json& constraint : root.value(kind, Json::array()))
      {
         const std::string name = constraint.value("name", "");
         if (!isNewer(constraint))
         {
            kept.push_back(constraint);
            continue;
         }
         forgetConstraint(root, kind, name);
         notes.push_back(name + " is left out: " + why);
      }
      if (root.contains(kind))
      {
         root[kind] = kept;
      }
   };
   takeOut(
      "transform", [](const Json& c) { return c.contains("properties"); }, "only Spine 4.3 lets one property of a bone drive another."
   );
   takeOut("slider", [](const Json&) { return true; }, "only Spine 4.3 has sliders.");
   root.erase("slider");
   for (const char* kind : {"ik", "physics"})
   {
      if (!root.contains(kind))
      {
         continue;
      }
      for (Json& constraint : root[kind])
      {
         if (constraint.erase("scaleY") > 0)
         {
            notes.push_back(constraint.value("name", "") + " keeps its width when its length changes: the other ways need Spine 4.3.");
         }
      }
   }
   return notes;
}

bool keepsConstraintsInOneList(const std::string& version)
{
   return version >= firstSingleListVersion;
}

void toConstraintLists(Json& root)
{
   const std::string version = root.contains("skeleton") ? root["skeleton"].value("spine", "") : "";
   if (!root.contains(singleList) && !keepsConstraintsInOneList(version))
   {
      return;
   }
   const Json constraints = root.value(singleList, Json::array());
   for (size_t i = 0; i < constraints.size(); ++i)
   {
      Json constraint = constraints[i];
      const std::string kind = constraint.value("type", "");
      constraint.erase("type");
      constraint["order"] = i;
      if (kind == "ik")
      {
         readIkWidth(constraint);
      }
      else if (kind == "transform")
      {
         readTransform(root, constraint);
      }
      else if (kind == "path")
      {
         renameField(constraint, "slot", "target");
      }
      if (std::ranges::find(constraintKinds, kind) != constraintKinds.end())
      {
         root[kind].push_back(std::move(constraint));
      }
   }
   root.erase(singleList);
   forEachAttachment(root, readLinkedMesh);

   SlotNames slots;
   for (const Json& slot : root.value("slots", Json::array()))
   {
      slots.push_back(slot.value("name", ""));
   }
   if (root.contains("animations"))
   {
      for (auto& [name, animation] : root["animations"].items())
      {
         mergeDrawOrderFolders(animation, slots);
      }
   }
}

void toSingleConstraintList(Json& root)
{
   std::vector<std::pair<int, Json>> ordered;
   for (const char* kind : constraintKinds)
   {
      for (const Json& listed : root.value(kind, Json::array()))
      {
         Json constraint = Json::object();
         constraint["type"] = kind;
         constraint.update(listed);
         const int order = constraint.value("order", static_cast<int>(ordered.size()));
         constraint.erase("order");
         if (constraint["type"] == "ik")
         {
            writeIkWidth(constraint);
         }
         else if (constraint["type"] == "transform")
         {
            writeTransform(root, constraint);
         }
         else if (constraint["type"] == "path")
         {
            renameField(constraint, "target", "slot");
         }
         ordered.emplace_back(order, std::move(constraint));
      }
      root.erase(kind);
   }
   forEachAttachment(root, writeLinkedMesh);
   if (ordered.empty())
   {
      return;
   }
   std::ranges::stable_sort(ordered, {}, &std::pair<int, Json>::first);
   // Before the skins, where Spine writes it too: loaders that read in one pass need it there.
   Json result = Json::object();
   Json constraints = Json::array();
   for (auto& [order, constraint] : ordered)
   {
      constraints.push_back(std::move(constraint));
   }
   for (const auto& [name, value] : root.items())
   {
      if (name == "skins")
      {
         result[singleList] = constraints;
      }
      result[name] = value;
   }
   if (!result.contains(singleList))
   {
      result[singleList] = constraints;
   }
   root = std::move(result);
}
