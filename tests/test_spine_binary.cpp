// Tests for Spine binary skeletons (.skel): the shipped examples and a skeleton with every kind
// of timeline survive JSON -> binary -> JSON, a .skel opens and saves like a .json, and damaged
// or unsupported files give a message instead of a crash.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "io/spine_binary.h"
#include "io/spine_json.h"
#include "io/spine_skeleton_file.h"

namespace
{
constexpr double relativeTolerance = 1e-4;  // binary files hold 32-bit floats

// Values a Spine file may leave out: then the other side may hold them, or the default.
bool isDefaultValue(const std::string& key, const OrderedJson& value, bool isScaleKey)
{
   static const std::set<std::string> oneByDefault{
      "scaleX", "scaleY", "mix", "mixRotate", "mixX", "mixY", "mixScaleX", "mixScaleY", "mixShearY", "inertia", "damping", "mass", "volume"
   };
   static const std::set<std::string> trueByDefault{"bendPositive", "constantSpeed", "timelines", "visible"};
   if (value.is_number())
   {
      return (value.get<double>() == 0) || ((oneByDefault.contains(key) || isScaleKey) && (value.get<double>() == 1));
   }
   if (value.is_boolean())
   {
      return value.get<bool>() == trueByDefault.contains(key);
   }
   if (value.is_string())
   {
      return (value == "normal") || ((key == "color") && (value == "ffffffff"));
   }
   return value.empty();
}

// A path holds one length per curve; Spine reads missing ones as 0.
bool sameLengths(const OrderedJson& a, const OrderedJson& b)
{
   for (size_t i = 0; i < std::max(a.size(), b.size()); ++i)
   {
      const double x = (i < a.size()) ? a[i].get<double>() : 0.0;
      const double y = (i < b.size()) ? b[i].get<double>() : 0.0;
      if (std::abs(x - y) > (relativeTolerance * std::max(1.0, std::abs(x))))
      {
         return false;
      }
   }
   return true;
}

// Where two skeletons differ (beyond float precision and left-out defaults), or "".
std::string differenceOf(const OrderedJson& a, const OrderedJson& b, const std::string& where)
{
   if (a.is_number() && b.is_number())
   {
      const double x = a.get<double>();
      const double y = b.get<double>();
      return (std::abs(x - y) <= (relativeTolerance * std::max(1.0, std::abs(x)))) ? "" : where;
   }
   if (a.is_array() && b.is_array())
   {
      if (where.ends_with("/lengths"))
      {
         return sameLengths(a, b) ? "" : where;
      }
      if (a.size() != b.size())
      {
         return where + " (length)";
      }
      for (size_t i = 0; i < a.size(); ++i)
      {
         if (const std::string d = differenceOf(a[i], b[i], where + "/" + std::to_string(i)); !d.empty())
         {
            return d;
         }
      }
      return "";
   }
   if (a.is_object() && b.is_object())
   {
      const bool isScaleKey = where.find("/scale") != std::string::npos;  // scale keys are 1 when left out
      for (const auto& [key, value] : a.items())
      {
         const std::string d = b.contains(key) ? differenceOf(value, b[key], where + "/" + key)
                                               : (isDefaultValue(key, value, isScaleKey) ? "" : where + "/" + key + " (missing)");
         if (!d.empty())
         {
            return d;
         }
      }
      for (const auto& [key, value] : b.items())
      {
         if (!a.contains(key) && !isDefaultValue(key, value, isScaleKey))
         {
            return where + "/" + key + " (added)";
         }
      }
      return "";
   }
   return (a == b) ? "" : where;
}

// Spine 4.2 renamed the bones' "transform" to "inherit"; binary files always come back as 4.2.
OrderedJson asSpine42(OrderedJson json)
{
   json["skeleton"].erase("spine");
   for (OrderedJson& bone : json["bones"])
   {
      if (bone.contains("transform"))
      {
         bone["inherit"] = bone["transform"];
         bone.erase("transform");
      }
   }
   return json;
}

OrderedJson withoutVersion(OrderedJson json)
{
   json["skeleton"].erase("spine");
   return json;
}

// JSON -> binary -> JSON keeps the skeleton, and a second pass gives the same bytes.
void checkRoundTrip(const Check& check, const OrderedJson& json, const std::string& name)
{
   const auto binary = spineBinaryFromJson(json);
   check(binary.has_value(), name + " is written as a binary skeleton" + (binary ? "" : ": " + binary.error()));
   if (!binary)
   {
      return;
   }
   const auto back = spineJsonFromBinary(*binary);
   check(back.has_value(), name + " is read back from its binary skeleton" + (back ? "" : ": " + back.error()));
   if (!back)
   {
      return;
   }
   const std::string difference = differenceOf(asSpine42(json), withoutVersion(*back), "");
   check(difference.empty(), name + " is the same after JSON -> binary -> JSON" + (difference.empty() ? "" : ": differs at " + difference));
   const auto again = spineBinaryFromJson(*back);
   const bool isSame = again && (*again == *binary);
   const auto readAgain = again ? spineJsonFromBinary(*again) : back;
   std::string changed = readAgain ? differenceOf(*back, *readAgain, "") : "unreadable";
   if (again && !isSame)
   {
      size_t at = 0;
      while ((at < again->size()) && (at < binary->size()) && ((*again)[at] == (*binary)[at]))
      {
         ++at;
      }
      changed += " byte " + std::to_string(at) + " of " + std::to_string(binary->size()) + "/" + std::to_string(again->size());
   }
   check(isSame, name + " gives the same binary skeleton when written again" + (isSame ? "" : ": changed at " + changed));
}

void checkExamples(const Check& check)
{
   const auto examples = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path().parent_path();
   for (const char* example : {"player", "relay", "boss"})
   {
      const auto file = examples / example / "spine" / (std::string(example) + ".json");
      const SpineLoadResult loaded = loadSpineJson(file, {});
      check(loaded.ok, std::string("the ") + example + " example opens");
      if (loaded.ok)
      {
         checkRoundTrip(check, toSpineJson(loaded.document), std::string("the ") + example + " example");
      }
   }
}

// Timelines and attachments the examples do not use.
constexpr const char* everyTimelineJson = R"({
 "skeleton": {"spine": "4.2.00", "images": "./images/", "fps": 24, "referenceScale": 50},
 "bones": [
  {"name": "root"},
  {"name": "arm", "parent": "root", "length": 40, "rotation": 30, "x": 5, "scaleX": 1.5, "shearY": 10, "inherit": "noScale", "color": "ff0000ff"},
  {"name": "hand", "parent": "arm", "x": 40, "skin": true, "icon": "star", "visible": false}
 ],
 "slots": [
  {"name": "body", "bone": "root", "attachment": "body", "color": "ff8080c0", "dark": "102030", "blend": "additive"},
  {"name": "mask", "bone": "root", "attachment": "clip"},
  {"name": "rope", "bone": "root", "attachment": "rope"},
  {"name": "tip", "bone": "hand", "attachment": "point", "visible": false}
 ],
 "ik": [{"name": "reach", "order": 2, "bones": ["arm"], "target": "hand", "mix": 0.5, "softness": 3, "bendPositive": false, "stretch": true}],
 "transform": [{"name": "follow", "order": 0, "bones": ["hand"], "target": "arm", "local": true, "rotation": 15, "y": 4, "shearY": 2,
   "mixRotate": 0.5, "mixX": 0.25, "mixScaleX": 0, "mixShearY": 0.75}],
 "path": [{"name": "along", "order": 1, "bones": ["arm"], "target": "rope", "positionMode": "fixed", "spacingMode": "percent",
   "rotateMode": "chainScale", "rotation": 5, "position": 20, "spacing": 0.1, "mixY": 0.5}],
 "physics": [{"name": "sway", "order": 3, "bone": "hand", "x": 0.5, "rotate": 1, "limit": 300, "fps": 30, "inertia": 0.5,
   "strength": 80, "damping": 0.9, "mass": 2, "wind": 1, "gravity": -2, "mix": 0.5, "windGlobal": true}],
 "skins": [
  {"name": "default", "attachments": {
   "body": {
    "body": {"type": "mesh", "uvs": [0, 0, 1, 0, 1, 1, 0, 1], "triangles": [0, 1, 2, 0, 2, 3], "vertices": [0, 0, 10, 0, 10, 10, 0, 10],
     "hull": 4, "edges": [0, 2, 2, 4], "width": 10, "height": 10, "color": "80ff80ff"},
    "heavy": {"type": "mesh", "path": "body", "uvs": [0, 0, 1, 0, 1, 1],
     "triangles": [0, 1, 2], "vertices": [1, 1, 0, 0, 1, 2, 1, 5, 0, 0.5, 2, 10, 0, 0.5, 1, 2, 0, 10, 1], "hull": 3},
    "frames": {"x": 2, "y": 3, "rotation": 45, "width": 20, "height": 30, "sequence": {"count": 4, "start": 0, "digits": 2, "setup": 1}},
    "box": {"type": "boundingbox", "vertexCount": 3, "vertices": [0, 0, 5, 0, 0, 5], "color": "123456ff"}
   },
   "mask": {"clip": {"type": "clipping", "end": "rope", "vertexCount": 3, "vertices": [0, 0, 8, 0, 0, 8]}},
   "rope": {"rope": {"type": "path", "closed": true, "constantSpeed": false, "vertexCount": 6,
    "vertices": [0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5], "lengths": [10, 20]}},
   "tip": {"point": {"type": "point", "x": 1, "y": 2, "rotation": 90}}
  }},
  {"name": "armor", "color": "00ff00ff", "bones": ["hand"], "ik": ["reach"], "physics": ["sway"], "attachments": {
   "body": {"body": {"name": "armor_body", "type": "linkedmesh", "parent": "body", "timelines": false, "width": 10, "height": 10}}
  }}
 ],
 "events": {"step": {"int": -3, "float": 0.5, "string": "left"}, "shout": {"audio": "shout.ogg", "volume": 0.5, "balance": -1}},
 "animations": {
  "everything": {
   "slots": {
    "body": {
     "attachment": [{"name": "body"}, {"time": 0.5, "name": null}],
     "rgba2": [{"light": "ff000080", "dark": "00ff00", "curve": "stepped"}, {"time": 1, "light": "ffffffff", "dark": "000000"}],
     "alpha": [{"value": 0.2, "curve": [0.25, 0.2, 0.75, 1]}, {"time": 1, "value": 1}]
    },
    "tip": {"rgb": [{"color": "ff0000"}, {"time": 1, "color": "0000ff"}], "rgb2": [{"light": "ff0000", "dark": "00ff00"}]}
   },
   "bones": {
    "arm": {
     "rotate": [{"value": 10, "curve": [0.3, 10, 0.6, 40]}, {"time": 0.5, "value": 40, "curve": "stepped"}, {"time": 1}],
     "translate": [{"x": 3, "curve": [0.2, 3, 0.4, 5, 0.2, 0, 0.4, 2]}, {"time": 0.6, "x": 5, "y": 2}],
     "translatex": [{"value": 1}], "translatey": [{"time": 0.2, "value": -1}],
     "scale": [{"x": 2}], "scalex": [{"value": 0.5}], "scaley": [{"value": 3}],
     "shear": [{"y": 4}], "shearx": [{"value": 5}], "sheary": [{"value": 6}],
     "inherit": [{"inherit": "onlyTranslation"}, {"time": 0.5}]
    }
   },
   "ik": {"reach": [{"mix": 0, "curve": [0.1, 0, 0.2, 1, 0.1, 0, 0.2, 2]}, {"time": 0.5, "softness": 2, "compress": true},
     {"time": 1, "mix": 0.5, "bendPositive": false, "stretch": true}]},
   "transform": {"follow": [{"mixRotate": 0.5, "mixX": 0.2, "mixScaleX": 0.7, "mixShearY": 0}, {"time": 1, "mixY": 0.3}]},
   "path": {"along": {"position": [{"value": 5}, {"time": 1, "value": 10}], "spacing": [{"value": 0.2}],
     "mix": [{"mixRotate": 0.5, "mixX": 0.25, "curve": "stepped"}, {"time": 1, "mixY": 0.5}]}},
   "physics": {"sway": {"inertia": [{"value": 0.5}], "strength": [{"value": 50}], "damping": [{"value": 0.2}], "mass": [{"value": 3}],
     "wind": [{"value": 2}], "gravity": [{"value": -1}], "mix": [{"value": 0.5}], "reset": [{"time": 0.25}]},
     "": {"wind": [{"time": 0.5, "value": 4}]}},
   "attachments": {"default": {"body": {
     "body": {"deform": [{"curve": [0.2, 0, 0.6, 1]}, {"time": 0.5, "offset": 2, "vertices": [1, 2, 3, 4]}, {"time": 1}]},
     "frames": {"sequence": [{"mode": "loop", "delay": 0.1}, {"time": 0.5, "mode": "pingpongReverse", "index": 2}]}
   }}},
   "drawOrder": [{"time": 0.25, "offsets": [{"slot": "body", "offset": 2}, {"slot": "tip", "offset": -2}]}, {"time": 0.75}],
   "events": [{"time": 0.1, "name": "step"}, {"time": 0.2, "name": "step", "int": 4, "float": 1.5, "string": "right"},
     {"time": 0.3, "name": "shout", "volume": 0.25}]
  },
  "empty": {}
 }
})";

void checkEveryTimeline(const Check& check)
{
   checkRoundTrip(check, OrderedJson::parse(everyTimelineJson), "a skeleton with every kind of timeline");
}

void checkOpeningAndSaving(const Check& check)
{
   const auto folder = emptyTestFolder("spine_binary");
   const auto player = std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path() / "player.json";
   const SpineLoadResult json = loadSpineJson(player, {});
   std::string error;
   const auto skel = folder / "player.skel";
   check(saveSpineSkeleton(json.document, skel, error), "a .skel file is saved" + (error.empty() ? "" : ": " + error));
   std::ifstream saved(skel, std::ios::binary);
   check(saved && (saved.peek() != '{'), "a .skel file holds the binary format, not JSON");

   const SpineLoadResult binary = loadSpineSkeleton(skel, {});
   check(binary.ok, "a .skel file opens" + (binary.ok ? "" : ": " + binary.error));
   check(
      binary.ok && (binary.document.rig.bones.size() == json.document.rig.bones.size()) &&
         (binary.document.animations.size() == json.document.animations.size()),
      "a .skel file holds the same bones and animations"
   );
   check(
      binary.document.imagesFolder == std::filesystem::absolute(folder / "../parts/").lexically_normal(), "a .skel file finds the images"
   );
   const std::string difference = differenceOf(asSpine42(toSpineJson(json.document)), withoutVersion(toSpineJson(binary.document)), "");
   check(difference.empty(), "a .skel file saves back what it opened" + (difference.empty() ? "" : ": differs at " + difference));
}

void checkBadFiles(const Check& check)
{
   const auto good = spineBinaryFromJson(OrderedJson::parse(everyTimelineJson));
   check(good.has_value(), "the test skeleton is written");
   if (!good)
   {
      return;
   }
   for (const size_t length : {size_t{0}, size_t{5}, good->size() / 3, good->size() - 1})
   {
      const auto cut = spineJsonFromBinary(std::span<const uint8_t>(good->data(), length));
      check(!cut.has_value(), "a cut-off binary skeleton (" + std::to_string(length) + " bytes) is refused");
   }
   OrderedJson older = OrderedJson::parse(everyTimelineJson);
   older["skeleton"]["spine"] = "4.2.00";
   auto bytes = *spineBinaryFromJson(older);
   constexpr size_t versionAt = 8 + 1;  // after the hash and the version's length
   bytes[versionAt + 2] = '1';          // "4.1.00"
   const auto refused = spineJsonFromBinary(bytes);
   check(
      !refused && refused.error().find("4.2") != std::string::npos, "a binary skeleton of another Spine version names the one Kinetik reads"
   );

   OrderedJson badMesh = OrderedJson::parse(everyTimelineJson);
   badMesh["skins"][0]["attachments"]["body"]["body"]["triangles"] = {0, 1, 2};
   const auto unwritable = spineBinaryFromJson(badMesh);
   check(!unwritable && (unwritable.error().find("body") != std::string::npos), "a mesh the binary format cannot hold is named");

   OrderedJson spine3 = OrderedJson::parse(everyTimelineJson);
   spine3["skeleton"]["spine"] = "3.8.99";
   check(!spineBinaryFromJson(spine3), "a Spine 3 skeleton is not written as binary");
}
}  // namespace

void testSpineBinary(const Check& check)
{
   checkExamples(check);
   checkEveryTimeline(check);
   checkOpeningAndSaving(check);
   checkBadFiles(check);
}
