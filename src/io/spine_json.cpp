#include "io/spine_json.h"
#include "core/slider.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "core/bone_transform.h"
#include "core/mesh_binding.h"
#include "core/path_attachments.h"
#include "io/json_fields.h"
#include "io/json_member.h"
#include "io/spine_43.h"
#include "io/spine_mesh_json.h"
#include "io/spine_paths.h"
#include "io/spine_sliders.h"
#include "io/spine_transform_constraints.h"

namespace
{
constexpr double frameSnapTolerance = 0.05;
constexpr double timeRoundingFactor = 10000.0;  // key times are written with four decimals
// Values closer than this count as equal: a channel that does not move, a neutral setup value.
constexpr double valueEpsilon = 1e-9;
constexpr std::array<double, 9> commonFrameRates{30, 24, 60, 12, 15, 20, 25, 10, 8};
constexpr const char* writtenSpineVersion = "4.1.00";
constexpr const char* physicsSpineVersion = "4.2.00";  // the first Spine with physics constraints
constexpr const char* globalSuffix = "Global";         // a physics setting the skeleton's keys change: "windGlobal"
constexpr int ikCurveChannels = 2;                     // Spine eases an IK key's mix and softness separately
constexpr int pathMixCurveChannels = 3;                // rotate, x and y
constexpr int rgbaCurveChannels = 4;
constexpr int rgbCurveChannels = 3;
constexpr int alphaCurveChannels = 1;
constexpr int rgba2CurveChannels = 7;  // light r, g, b, a, then dark r, g, b
constexpr int rgb2CurveChannels = 6;   // light r, g, b, then dark r, g, b
constexpr double colorChannelMaximum = 255.0;
constexpr size_t rgbHexDigits = 6;
constexpr size_t rgbaHexDigits = 8;

// The values of one key that a curve eases: one per channel.
constexpr int transformMixCurveChannels = 6;                 // rotate, x, y, scale x, scale y, shear y
using CurveValues = std::array<double, rgba2CurveChannels>;  // room for the most channels a key has

double roundedTime(double seconds)
{
   return std::round(seconds * timeRoundingFactor) / timeRoundingFactor;
}

double keyTime(int frame, double frameMs)
{
   return roundedTime(frame * frameMs / millisecondsPerSecond);
}

int toFrame(double seconds, double frameMs)
{
   return static_cast<int>(std::lround(seconds * millisecondsPerSecond / frameMs));
}

// A Spine colour, "rrggbb" or "rrggbbaa" in hex; anything else gives `fallback`. A colour
// without alpha keeps the fallback's alpha.
Color parseColor(const OrderedJson& j, const Color& fallback)
{
   if (!j.is_string())
   {
      return fallback;
   }
   const std::string hex = j.get<std::string>();
   if ((hex.size() != rgbHexDigits) && (hex.size() != rgbaHexDigits))
   {
      return fallback;
   }
   std::array<double, rgbaCurveChannels> channels{0, 0, 0, fallback.a * colorChannelMaximum};
   for (size_t c = 0; c < hex.size() / 2; ++c)
   {
      try
      {
         channels[c] = std::stoi(hex.substr(c * 2, 2), nullptr, 16);
      }
      catch (const std::exception&)
      {
         return fallback;
      }
   }
   return {
      channels[0] / colorChannelMaximum,
      channels[1] / colorChannelMaximum,
      channels[2] / colorChannelMaximum,
      channels[3] / colorChannelMaximum
   };
}

std::string colorHex(const Color& color)
{
   auto byte = [](double channel) { return static_cast<unsigned>(std::lround(std::clamp(channel, 0.0, 1.0) * colorChannelMaximum)); };
   char hex[rgbaHexDigits + 1];
   std::snprintf(hex, sizeof(hex), "%02x%02x%02x%02x", byte(color.r), byte(color.g), byte(color.b), byte(color.a));
   return hex;
}

// The first value channel that changes between the two keys (0 if none does). Spine stores
// handles per channel, four numbers each; IK keys keep one curve for all of them.
size_t firstChangingChannel(const OrderedJson& handles, std::span<const double> from, std::span<const double> to)
{
   for (size_t c = 0; c < from.size(); ++c)
   {
      if ((std::abs(to[c] - from[c]) > valueEpsilon) && (handles.size() >= (c + 1) * 4))
      {
         return c;
      }
   }
   return 0;
}

// The span of one key's curve: when it starts and ends, and the values of each channel.
struct CurveSpan
{
   double time0 = 0;
   double time1 = 0;
   std::span<const double> from;
   std::span<const double> to;
};

// One channel of Spine 4's absolute bezier handles (four numbers from `base`), normalized. A
// channel whose keys are equal keeps the handles' heights as value offsets: its bump.
Curve readBezierChannel(const OrderedJson& h, size_t base, const CurveSpan& span, size_t channel)
{
   const double duration = span.time1 - span.time0;
   const double from = span.from[channel];
   const double dv = span.to[channel] - from;
   const double x1 = std::clamp((h[base + 0].get<double>() - span.time0) / duration, 0.0, 1.0);
   const double x2 = std::clamp((h[base + 2].get<double>() - span.time0) / duration, 0.0, 1.0);
   const double height1 = h[base + 1].get<double>() - from;
   const double height2 = h[base + 3].get<double>() - from;
   Curve curve{CurveType::Bezier, {x1, x1, x2, x2}};
   if (std::abs(dv) > valueEpsilon)
   {
      curve.handles[1] = height1 / dv;
      curve.handles[3] = height2 / dv;
   }
   else
   {
      curve.valueOffsets = {height1, height2};
   }
   return curve;
}

// The curve of a key whose curve is not a Spine 4 handle array (none, a name, Spine 3.8's
// normalized numbers), or nothing if it is one.
std::optional<Curve> readNamedCurve(const OrderedJson& key)
{
   const auto it = key.find("curve");
   if (it == key.end())
   {
      return Curve{};
   }
   if (it->is_string())
   {
      return Curve{(it->get<std::string>() == "stepped") ? CurveType::Stepped : CurveType::Linear};
   }
   if (it->is_number())
   {
      // Spine 3.8: normalized handles in curve, c2, c3, c4.
      return Curve{CurveType::Bezier, {it->get<double>(), numberOr(key, "c2", 0), numberOr(key, "c3", 1), numberOr(key, "c4", 1)}};
   }
   return std::nullopt;
}

bool hasHandleArray(const OrderedJson& key, const CurveSpan& span, size_t channels)
{
   const OrderedJson& h = key["curve"];
   return h.is_array() && (h.size() >= channels * 4) && (span.time1 > span.time0);
}

// One curve for all channels (IK keys): the handles of the first channel that changes.
Curve readSharedCurve(const OrderedJson& key, const CurveSpan& span)
{
   if (const std::optional<Curve> named = readNamedCurve(key))
   {
      return *named;
   }
   if (!hasHandleArray(key, span, 1))
   {
      return {};
   }
   const OrderedJson& h = key["curve"];
   const size_t channel = firstChangingChannel(h, span.from, span.to);
   Curve curve = readBezierChannel(h, channel * 4, span, channel);
   curve.valueOffsets = {0.0, 0.0};  // a shared curve has no unit to bulge in
   return curve;
}

bool isNearlySame(const Curve& a, const Curve& b)
{
   constexpr double tolerance = 1e-6;  // values pass through the four-decimal key times
   bool same = a.type == b.type;
   for (size_t i = 0; i < a.handles.size(); ++i)
   {
      same = same && (std::abs(a.handles[i] - b.handles[i]) <= tolerance);
   }
   for (size_t i = 0; i < a.valueOffsets.size(); ++i)
   {
      same = same && (std::abs(a.valueOffsets[i] - b.valueOffsets[i]) <= tolerance);
   }
   return same;
}

template <typename Value>
void readEasing(Key<Value>& key, const OrderedJson& k, const CurveSpan& span)
{
   key.curve = readSharedCurve(k, span);
}

void readEasing(Key<double>& key, const OrderedJson& k, const CurveSpan& span)
{
   const std::optional<Curve> named = readNamedCurve(k);
   key.curve = named ? *named : (hasHandleArray(k, span, 1) ? readBezierChannel(k["curve"], 0, span, 0) : Curve{});
}

// Move and scale keys: x and y each have their own curve in Spine. They stay linked when they
// are the same, or when one axis does not move and has no bump, so its curve shapes nothing.
void readEasing(Key<Vec2>& key, const OrderedJson& k, const CurveSpan& span)
{
   if (const std::optional<Curve> named = readNamedCurve(k))
   {
      key.curve = *named;
      return;
   }
   if (!hasHandleArray(k, span, 1))
   {
      return;
   }
   const OrderedJson& h = k["curve"];
   const bool hasOwnY = hasHandleArray(k, span, 2);
   const Curve x = readBezierChannel(h, 0, span, 0);
   const Curve y = hasOwnY ? readBezierChannel(h, 4, span, 1) : x;
   auto isShaping = [&span](const Curve& curve, size_t channel)
   { return (std::abs(span.to[channel] - span.from[channel]) > valueEpsilon) || curve.hasValueOffsets(); };
   if (!isShaping(x, 0) && isShaping(y, 1))
   {
      key.curve = y;
      return;
   }
   key.curve = x;
   if (isShaping(y, 1) && !isNearlySame(x, y))
   {
      key.curveY = y;
   }
}

// Deform keys ease one progress from 0 to 1 for all points together, whatever the points do.
constexpr std::array<double, 1> deformProgressStart{0.0};
constexpr std::array<double, 1> deformProgressEnd{1.0};

void readEasing(Key<VertexOffsets>& key, const OrderedJson& k, const CurveSpan& span)
{
   key.curve = readSharedCurve(k, {span.time0, span.time1, deformProgressStart, deformProgressEnd});
}

// The curve that eases each value channel of a key: x and y may differ, the rest share one.
template <typename Value>
std::vector<Curve> channelCurves(const Key<Value>& key, size_t channels)
{
   return std::vector<Curve>(channels, key.curve);
}

std::vector<Curve> channelCurves(const Key<Vec2>& key, size_t)
{
   return {key.curve, curveOfY(key)};
}

// Spine 4 writes absolute handles, four numbers per channel; a key holds as a whole.
void writeCurves(OrderedJson& key, const std::vector<Curve>& curves, const CurveSpan& span)
{
   if (curves.front().type == CurveType::Stepped)
   {
      key["curve"] = "stepped";
      return;
   }
   if (std::ranges::all_of(curves, [](const Curve& c) { return c.type != CurveType::Bezier; }))
   {
      return;
   }
   OrderedJson handles = OrderedJson::array();
   const double duration = span.time1 - span.time0;
   for (size_t c = 0; c < span.from.size(); ++c)
   {
      const Curve& curve = curves[c];
      const bool isBezier = curve.type == CurveType::Bezier;
      const std::array<double, 4>& h = isBezier ? curve.handles : linearBezierHandles;
      const double dv = span.to[c] - span.from[c];
      double height1 = span.from[c] + h[1] * dv;
      double height2 = span.from[c] + h[3] * dv;
      if (isBezier && curve.hasValueOffsets())
      {
         height1 += curve.valueOffsets[0];
         height2 += curve.valueOffsets[1];
      }
      handles.push_back(roundedTime(span.time0 + h[0] * duration));
      handles.push_back(height1);
      handles.push_back(roundedTime(span.time0 + h[2] * duration));
      handles.push_back(height2);
   }
   key["curve"] = handles;
}

template <typename Value>
void writeEasing(OrderedJson& k, const Key<Value>& key, const CurveSpan& span)
{
   writeCurves(k, channelCurves(key, span.from.size()), span);
}

void writeEasing(OrderedJson& k, const Key<VertexOffsets>& key, const CurveSpan& span)
{
   writeCurves(k, {key.curve}, {span.time0, span.time1, deformProgressStart, deformProgressEnd});
}

// Calls `visit(skin, slot, attachment, keys)` for every deform timeline of an animation: Spine
// 4.1's "attachments" (skin, slot, attachment, then "deform") and the older "deform" (skin, slot,
// attachment, then the keys).
template <typename Visit>
void forEachDeformTimeline(const OrderedJson& a, Visit&& visit)
{
   for (const char* group : {"attachments", "deform"})
   {
      const bool isNested = std::string(group) == "attachments";
      for (const auto& [skin, slots] : memberOrEmptyObject(a, group).items())
      {
         for (const auto& [slot, attachments] : slots.items())
         {
            for (const auto& [attachment, timelines] : attachments.items())
            {
               if (!isNested)
               {
                  visit(skin, slot, attachment, timelines);
               }
               else if (timelines.contains("deform"))
               {
                  visit(skin, slot, attachment, timelines["deform"]);
               }
            }
         }
      }
   }
}

std::vector<double> allKeyTimes(const OrderedJson& animations)
{
   std::vector<double> times;
   auto collect = [&times](const OrderedJson& keys)
   {
      if (!keys.is_array())
      {
         return;
      }
      for (const auto& k : keys)
      {
         times.push_back(numberOr(k, "time", 0));
      }
   };
   for (const auto& [name, animation] : animations.items())
   {
      for (const char* group : {"bones", "slots", "physics"})
      {
         if (!animation.contains(group))
         {
            continue;
         }
         for (const auto& [owner, timelines] : animation[group].items())
         {
            for (const auto& [type, keys] : timelines.items())
            {
               collect(keys);
            }
         }
      }
      if (animation.contains("ik"))
      {
         for (const auto& [owner, keys] : animation["ik"].items())
         {
            collect(keys);
         }
      }
      for (const char* timeline : {"drawOrder", "draworder", "events"})
      {
         if (animation.contains(timeline))
         {
            collect(animation[timeline]);
         }
      }
      forEachDeformTimeline(
         animation, [&collect](const std::string&, const std::string&, const std::string&, const OrderedJson& keys) { collect(keys); }
      );
   }
   return times;
}

double inferFrameRate(const OrderedJson& root)
{
   if (root.contains("skeleton") && root["skeleton"].contains("fps"))
   {
      return root["skeleton"]["fps"].get<double>();
   }
   const std::vector<double> times = root.contains("animations") ? allKeyTimes(root["animations"]) : std::vector<double>{};
   for (double fps : commonFrameRates)
   {
      const bool fits =
         std::ranges::all_of(times, [fps](double t) { return std::abs(t * fps - std::round(t * fps)) < frameSnapTolerance; });
      if (fits)
      {
         return fps;
      }
   }
   return commonFrameRates.front();
}

// Spine 4.2 calls a bone's transform mode "inherit"; older versions "transform".
constexpr const char* inheritKey = "inherit";
constexpr const char* transformKey = "transform";
constexpr const char* firstInheritVersion = "4.2";

// How the width follows a changed length, in the constraints of Spine 4.3.
constexpr const char* widthKey = "scaleY";

void readBones(const OrderedJson& root, Rig& rig)
{
   for (const auto& b : root.value("bones", OrderedJson::array()))
   {
      BoneData bone;
      bone.name = b.value("name", "");
      bone.parent = b.contains("parent") ? rig.findBone(b["parent"].get<std::string>()) : -1;
      bone.position = {numberOr(b, "x", 0), numberOr(b, "y", 0)};
      bone.rotation = numberOr(b, "rotation", 0);
      bone.scale = {numberOr(b, "scaleX", 1), numberOr(b, "scaleY", 1)};
      bone.length = numberOr(b, "length", 0);
      bone.shear = {numberOr(b, "shearX", 0), numberOr(b, "shearY", 0)};
      bone.color = b.value("color", "");
      bone.transform = transformModeNamed(b.value(inheritKey, b.value(transformKey, "normal")));
      rig.bones.push_back(bone);
   }
}

// Spine's names of the slot blend modes.
constexpr std::array<std::pair<BlendMode, const char*>, 4> blendModeNames{{
   {BlendMode::Normal, "normal"},
   {BlendMode::Additive, "additive"},
   {BlendMode::Multiply, "multiply"},
   {BlendMode::Screen, "screen"},
}};

BlendMode blendModeNamed(const std::string& name)
{
   for (const auto& [mode, modeName] : blendModeNames)
   {
      if (name == modeName)
      {
         return mode;
      }
   }
   return BlendMode::Normal;
}

const char* blendModeName(BlendMode mode)
{
   for (const auto& [m, modeName] : blendModeNames)
   {
      if (m == mode)
      {
         return modeName;
      }
   }
   return "normal";
}

void readSlots(const OrderedJson& root, Rig& rig)
{
   for (const auto& s : root.value("slots", OrderedJson::array()))
   {
      SlotData slot;
      slot.name = s.value("name", "");
      slot.bone = std::max(0, rig.findBone(s.value("bone", "root")));
      if (s.contains("attachment") && s["attachment"].is_string())
      {
         slot.setupAttachment = s["attachment"].get<std::string>();
      }
      if (s.contains("dark"))
      {
         slot.dark = parseColor(s["dark"], Color{0, 0, 0});
      }
      if (s.contains("color"))
      {
         slot.color = parseColor(s["color"], slot.color);
      }
      slot.blend = blendModeNamed(s.value("blend", ""));
      rig.slots.push_back(slot);
   }
}

// Calls `visit(name, attachments)` for every skin: Spine 4 lists skins as objects with a name,
// Spine 3 maps names to attachments.
template <typename Visit>
void forEachSkin(const OrderedJson& root, Visit&& visit)
{
   const OrderedJson& skins = memberOrEmptyObject(root, "skins");
   if (skins.is_array())
   {
      for (const auto& skin : skins)
      {
         visit(skin.value("name", ""), memberOrEmptyObject(skin, "attachments"));
      }
      return;
   }
   for (const auto& [name, attachments] : skins.items())
   {
      visit(name, attachments);
   }
}

RegionAttachment readRegion(const std::string& name, const OrderedJson& a, int slotBone)
{
   RegionAttachment region;
   region.name = name;
   region.path = a.value("path", "");
   region.position = {numberOr(a, "x", 0), numberOr(a, "y", 0)};
   region.rotation = numberOr(a, "rotation", 0);
   region.scale = {numberOr(a, "scaleX", 1), numberOr(a, "scaleY", 1)};
   region.width = numberOr(a, "width", 0);
   region.height = numberOr(a, "height", 0);
   if (a.contains("sequence") && a["sequence"].is_object())
   {
      const OrderedJson& s = a["sequence"];
      Sequence sequence;
      sequence.count = std::max(1, s.value("count", 1));
      sequence.start = s.value("start", 1);
      sequence.digits = s.value("digits", 0);
      sequence.setupIndex = std::clamp(s.value("setup", 0), 0, sequence.count - 1);
      region.sequence = sequence;
   }
   readMesh(a, slotBone, region);
   return region;
}

// Calls `add(slot, region)` for every picture attachment (region or mesh) of a skin whose slot the
// rig knows.
template <typename Add>
void readRegions(const OrderedJson& attachments, const Rig& rig, Add&& add)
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
         if (isPictureAttachment(a))
         {
            add(slot, readRegion(name, a, rig.slots[slot].bone));
         }
      }
   }
}

// A bounding box with plain corners; one with bone weights (its vertex list is longer than two
// numbers per corner) stays in the file untouched.
void readBoundingBox(const std::string& name, const OrderedJson& a, SlotData& slot)
{
   const OrderedJson vertices = a.value("vertices", OrderedJson::array());
   const size_t count = a.contains("vertexCount") ? a["vertexCount"].get<size_t>() : vertices.size() / 2;
   if (!vertices.is_array() || (vertices.size() != count * 2))
   {
      return;
   }
   BoundingBoxAttachment box{name, {}};
   for (size_t i = 0; i < count; ++i)
   {
      box.vertices.push_back({vertices[i * 2].get<double>(), vertices[i * 2 + 1].get<double>()});
   }
   slot.boundingBoxes.push_back(std::move(box));
}

// The bounding boxes of the default skin; other skins keep theirs untouched in the file.
void readBoundingBoxes(const OrderedJson& attachments, Rig& rig)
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
         if (a.value("type", "") == "boundingbox")
         {
            readBoundingBox(name, a, rig.slots[slot]);
         }
      }
   }
}

// The masks of the default skin, after all slots are known (a mask names the slot it ends at).
void readClippings(const OrderedJson& attachments, Rig& rig)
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
         if (a.value("type", "") != "clipping")
         {
            continue;
         }
         const OrderedJson vertices = a.value("vertices", OrderedJson::array());
         const size_t count = a.contains("vertexCount") ? a["vertexCount"].get<size_t>() : vertices.size() / 2;
         ClippingAttachment clipping{name, readInfluences(vertices, count, rig.slots[slot].bone), rig.findSlot(a.value("end", ""))};
         rig.slots[slot].clippings.push_back(std::move(clipping));
      }
   }
}

void readSkins(const OrderedJson& root, Rig& rig)
{
   forEachSkin(
      root,
      [&rig](const std::string& name, const OrderedJson& attachments)
      {
         if (name == defaultSkinName)
         {
            readRegions(
               attachments, rig, [&rig](int slot, const RegionAttachment& region) { rig.slots[slot].attachments.push_back(region); }
            );
            readBoundingBoxes(attachments, rig);
            readClippings(attachments, rig);
            readPathAttachments(
               attachments, rig, [&rig](int slot, PathAttachment path) { rig.slots[slot].paths.push_back(std::move(path)); }
            );
            return;
         }
         Skin skin;
         skin.name = name;
         readRegions(attachments, rig, [&skin](int slot, const RegionAttachment& region) { skin.attachments.push_back({slot, region}); });
         readPathAttachments(attachments, rig, [&skin](int slot, PathAttachment path) { skin.paths.push_back({slot, std::move(path)}); });
         rig.skins.push_back(std::move(skin));
      }
   );
   syncLinkedMeshes(rig);
}

// Spine's IK fields, in setup constraints and timeline keys alike; absent fields take `fallback`.
IkValue readIkValue(const OrderedJson& j, const IkValue& fallback)
{
   IkValue value;
   value.mix = numberOr(j, "mix", fallback.mix);
   value.softness = numberOr(j, "softness", fallback.softness);
   value.bendPositive = j.value("bendPositive", fallback.bendPositive);
   value.compress = j.value("compress", fallback.compress);
   value.stretch = j.value("stretch", fallback.stretch);
   return value;
}

void readIk(const OrderedJson& root, Rig& rig)
{
   std::vector<std::pair<int, IkConstraintData>> ordered;
   for (const auto& c : root.value("ik", OrderedJson::array()))
   {
      IkConstraintData ik;
      ik.name = c.value("name", "");
      for (const auto& b : c.value("bones", OrderedJson::array()))
      {
         ik.bones.push_back(rig.findBone(b.get<std::string>()));
      }
      ik.target = rig.findBone(c.value("target", ""));
      ik.setup = readIkValue(c, IkValue{});
      ik.width = widthModeNamed(c.value(widthKey, c.value("uniform", false) ? "uniform" : ""));
      ik.order = c.value("order", static_cast<int>(ordered.size()));
      const bool valid = (ik.target >= 0) && !ik.bones.empty() && std::ranges::none_of(ik.bones, [](int b) { return b < 0; });
      if (valid)
      {
         ordered.emplace_back(ik.order, ik);
      }
   }
   std::ranges::stable_sort(ordered, {}, &std::pair<int, IkConstraintData>::first);
   for (auto& [order, ik] : ordered)
   {
      rig.ikConstraints.push_back(ik);
   }
}

template <typename Value, typename ReadValue>
Keys<Value> readKeys(const OrderedJson& keys, double frameMs, int channels, ReadValue readValue)
{
   Keys<Value> result;
   if (!keys.is_array())
   {
      return result;
   }
   for (size_t i = 0; i < keys.size(); ++i)
   {
      const OrderedJson& k = keys[i];
      CurveValues from{};
      Key<Value> key;
      key.frame = toFrame(numberOr(k, "time", 0), frameMs);
      key.value = readValue(k, from);
      if (i + 1 < keys.size())
      {
         CurveValues to{};
         readValue(keys[i + 1], to);
         const CurveSpan span{
            numberOr(k, "time", 0), numberOr(keys[i + 1], "time", 0), std::span(from).first(channels), std::span(to).first(channels)
         };
         readEasing(key, k, span);
      }
      else if (k.contains("curve") && k["curve"].is_string())
      {
         key.curve.type = CurveType::Stepped;
      }
      result.push_back(key);
   }
   return result;
}

void readBoneTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   auto readRotate = [](const OrderedJson& k, CurveValues& raw)
   {
      raw[0] = k.contains("value") ? numberOr(k, "value", 0) : numberOr(k, "angle", 0);
      return raw[0];
   };
   auto readVec = [](double fallback)
   {
      return [fallback](const OrderedJson& k, CurveValues& raw)
      {
         raw = {numberOr(k, "x", fallback), numberOr(k, "y", fallback)};
         return Vec2{raw[0], raw[1]};
      };
   };
   for (const auto& [boneName, timelines] : memberOrEmptyObject(a, "bones").items())
   {
      const int bone = rig.findBone(boneName);
      if (bone < 0)
      {
         continue;
      }
      BoneTimelines t;
      t.rotate = readKeys<double>(timelines.value("rotate", OrderedJson::array()), frameMs, 1, readRotate);
      t.translate = readKeys<Vec2>(timelines.value("translate", OrderedJson::array()), frameMs, 2, readVec(0));
      t.scale = readKeys<Vec2>(timelines.value("scale", OrderedJson::array()), frameMs, 2, readVec(1));
      t.shear = readKeys<Vec2>(timelines.value("shear", OrderedJson::array()), frameMs, 2, readVec(0));
      if (!t.isEmpty())
      {
         animation.bones[bone] = std::move(t);
      }
   }
}

void readAttachmentTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [slotName, timelines] : memberOrEmptyObject(a, "slots").items())
   {
      const int slot = rig.findSlot(slotName);
      if ((slot < 0) || !timelines.contains("attachment"))
      {
         continue;
      }
      Keys<AttachmentName> keys;
      for (const auto& k : timelines["attachment"])
      {
         AttachmentName value;
         if (k.contains("name") && k["name"].is_string())
         {
            value = k["name"].get<std::string>();
         }
         keys.push_back({toFrame(numberOr(k, "time", 0), frameMs), value, {CurveType::Stepped, {}}});
      }
      animation.attachments[slot] = std::move(keys);
   }
}

void readIkTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [ikName, keys] : memberOrEmptyObject(a, "ik").items())
   {
      const int constraint = rig.findIkConstraint(ikName);
      if (constraint < 0)
      {
         continue;
      }
      // A key without a field takes Spine's default, except the bend, which follows the setup pose.
      IkValue defaults;
      defaults.bendPositive = rig.ikConstraints[constraint].setup.bendPositive;
      animation.ik[constraint] = readKeys<IkValue>(
         keys,
         frameMs,
         ikCurveChannels,
         [defaults](const OrderedJson& k, CurveValues& raw)
         {
            const IkValue value = readIkValue(k, defaults);
            raw = {value.mix, value.softness};
            return value;
         }
      );
   }
}

// Spine's event fields, in event definitions and event keys alike; absent fields take `fallback`.
EventValue readEventValue(const OrderedJson& j, const EventValue& fallback)
{
   EventValue value;
   value.intValue = j.value("int", fallback.intValue);
   value.floatValue = numberOr(j, "float", fallback.floatValue);
   value.stringValue = j.value("string", fallback.stringValue);
   value.volume = numberOr(j, "volume", fallback.volume);
   value.balance = numberOr(j, "balance", fallback.balance);
   return value;
}

void readEventDefinitions(const OrderedJson& root, Rig& rig)
{
   for (const auto& [name, e] : memberOrEmptyObject(root, "events").items())
   {
      rig.events.push_back({name, readEventValue(e, EventValue{}), e.value("audio", "")});
   }
}

// Spine shows the setup value before a timeline's first key; a held key at frame 0 does the same here.
template <typename Value>
void holdSetupBeforeFirstKey(Keys<Value>& keys, const Value& setup)
{
   if (!keys.empty() && (keys.front().frame > 0))
   {
      keys.insert(keys.begin(), {0, setup, {CurveType::Stepped}});
   }
}

// Spine 4's path keys hold "value" and the three mixes; Spine 3.8's named them after the timeline.
void readPathTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [constraintName, timelines] : memberOrEmptyObject(a, "path").items())
   {
      const int constraint = rig.findPathConstraint(constraintName);
      if (constraint < 0)
      {
         continue;
      }
      const PathValue& setup = rig.pathConstraints[constraint].setup;
      auto readNumber = [](const char* legacyName, double fallback)
      {
         return [legacyName, fallback](const OrderedJson& k, CurveValues& raw)
         {
            raw[0] = numberOr(k, "value", numberOr(k, legacyName, fallback));
            return raw[0];
         };
      };
      PathTimelines t;
      t.position = readKeys<double>(timelines.value("position", OrderedJson::array()), frameMs, 1, readNumber("position", 0));
      t.spacing = readKeys<double>(timelines.value("spacing", OrderedJson::array()), frameMs, 1, readNumber("spacing", 0));
      t.mix = readKeys<PathMix>(
         timelines.value("mix", OrderedJson::array()),
         frameMs,
         pathMixCurveChannels,
         [](const OrderedJson& k, CurveValues& raw)
         {
            PathMix mix;
            mix.rotate = numberOr(k, "mixRotate", numberOr(k, "rotateMix", 1));
            mix.x = numberOr(k, "mixX", numberOr(k, "translateMix", 1));
            mix.y = numberOr(k, "mixY", mix.x);
            raw = {mix.rotate, mix.x, mix.y};
            return mix;
         }
      );
      holdSetupBeforeFirstKey(t.position, setup.position);
      holdSetupBeforeFirstKey(t.spacing, setup.spacing);
      holdSetupBeforeFirstKey(t.mix, setup.mix);
      if (!t.isEmpty())
      {
         animation.paths[constraint] = std::move(t);
      }
   }
}

void readTransformTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [constraintName, keys] : memberOrEmptyObject(a, "transform").items())
   {
      const int constraint = rig.findTransformConstraint(constraintName);
      if (constraint < 0)
      {
         continue;
      }
      Keys<TransformMix> mixes = readKeys<TransformMix>(
         keys,
         frameMs,
         transformMixCurveChannels,
         [](const OrderedJson& k, CurveValues& raw)
         {
            const TransformMix mix = readTransformMix(k);
            raw = {mix.rotate, mix.x, mix.y, mix.scaleX, mix.scaleY, mix.shearY};
            return mix;
         }
      );
      holdSetupBeforeFirstKey(mixes, rig.transformConstraints[constraint].setup);
      if (!mixes.empty())
      {
         animation.transforms[constraint] = std::move(mixes);
      }
   }
}

// A slider's keys hold seconds of the animation it plays.
void readSliderTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [name, timelines] : memberOrEmptyObject(a, "slider").items())
   {
      const int index = rig.findSlider(name);
      if (index < 0)
      {
         continue;
      }
      const SliderConstraintData& slider = rig.sliders[index];
      const auto readNumber = [](double unit)
      {
         return [unit](const OrderedJson& k, CurveValues& raw)
         {
            raw[0] = numberOr(k, "value", 1);
            return raw[0] * unit;
         };
      };
      const double framesPerSecond = millisecondsPerSecond / slider.played.frameMilliseconds;
      SliderTimelines t;
      t.frame = readKeys<double>(timelines.value("time", OrderedJson::array()), frameMs, 1, readNumber(framesPerSecond));
      t.mix = readKeys<double>(timelines.value("mix", OrderedJson::array()), frameMs, 1, readNumber(1));
      holdSetupBeforeFirstKey(t.frame, slider.setup.frame);
      holdSetupBeforeFirstKey(t.mix, slider.setup.mix);
      if (!t.frame.empty() || !t.mix.empty())
      {
         animation.sliders[index] = std::move(t);
      }
   }
}

// The colour keys of one slot: Spine 4's "rgba", or "rgb" and "alpha" (merged), or Spine 3's "color".
Keys<Color> readColorKeys(const OrderedJson& timelines, const Color& setup, double frameMs)
{
   auto rgbaReader = [setup](const OrderedJson& k, CurveValues& raw)
   {
      const Color c = parseColor(k.contains("color") ? k["color"] : OrderedJson(), setup);
      raw = {c.r, c.g, c.b, c.a};
      return c;
   };
   for (const char* name : {"rgba", "color"})
   {
      if (timelines.contains(name))
      {
         return readKeys<Color>(timelines[name], frameMs, rgbaCurveChannels, rgbaReader);
      }
   }
   const Keys<Color> rgb = readKeys<Color>(timelines.value("rgb", OrderedJson::array()), frameMs, rgbCurveChannels, rgbaReader);
   const Keys<Color> alpha = readKeys<Color>(
      timelines.value("alpha", OrderedJson::array()),
      frameMs,
      alphaCurveChannels,
      [setup](const OrderedJson& k, CurveValues& raw)
      {
         Color c = setup;
         c.a = numberOr(k, "value", setup.a);
         raw = {c.a};
         return c;
      }
   );
   if (rgb.empty() || alpha.empty())
   {
      return rgb.empty() ? alpha : rgb;
   }
   // Both: one key wherever either has one, its colour from "rgb" and its alpha from "alpha".
   Keys<Color> merged;
   for (const Keys<Color>* source : {&rgb, &alpha})
   {
      for (const auto& key : *source)
      {
         Color c = *sampleKeys(rgb, key.frame);
         c.a = sampleKeys(alpha, key.frame)->a;
         setKey(merged, key.frame, c);
         findKey(merged, key.frame)->curve = key.curve;
      }
   }
   return merged;
}

// A light colour and a tint black, as one of Spine's two-colour keys holds them.
struct TwoColor
{
   Color light;
   Color dark;
};

// Spine's two-colour keys of one slot: "rgba2", or "rgb2" (the light colour without alpha). The
// light colours go to `light`, the tint blacks to `dark`; both ease the same way.
void readTwoColorKeys(const OrderedJson& timelines, const SlotData& setup, double frameMs, Keys<Color>& light, Keys<Color>& dark)
{
   const bool hasAlpha = timelines.contains("rgba2");
   const OrderedJson& keys = hasAlpha ? timelines["rgba2"] : timelines["rgb2"];
   const Color setupDark = setup.dark.value_or(Color{0, 0, 0, 1});
   auto read = [&](const OrderedJson& k, CurveValues& raw)
   {
      TwoColor c{parseColor(k.contains("light") ? k["light"] : OrderedJson(), setup.color), Color{}};
      c.dark = parseColor(k.contains("dark") ? k["dark"] : OrderedJson(), setupDark);
      c.dark.a = 1;
      if (hasAlpha)
      {
         raw = {c.light.r, c.light.g, c.light.b, c.light.a, c.dark.r, c.dark.g, c.dark.b};
      }
      else
      {
         c.light.a = setup.color.a;
         raw = {c.light.r, c.light.g, c.light.b, c.dark.r, c.dark.g, c.dark.b};
      }
      return c;
   };
   const int channels = hasAlpha ? rgba2CurveChannels : rgb2CurveChannels;
   light = readKeys<Color>(keys, frameMs, channels, [&](const OrderedJson& k, CurveValues& raw) { return read(k, raw).light; });
   dark = readKeys<Color>(keys, frameMs, channels, [&](const OrderedJson& k, CurveValues& raw) { return read(k, raw).dark; });
}

void readColorTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [slotName, timelines] : memberOrEmptyObject(a, "slots").items())
   {
      const int slot = rig.findSlot(slotName);
      if (slot < 0)
      {
         continue;
      }
      const SlotData& setup = rig.slots[slot];
      Keys<Color> keys = readColorKeys(timelines, setup.color, frameMs);
      Keys<Color> darkKeys;
      if (timelines.contains("rgba2") || timelines.contains("rgb2"))
      {
         // Light colour keys of their own come first; the two-colour keys then hold only the dark.
         Keys<Color> twoColorLight;
         readTwoColorKeys(timelines, setup, frameMs, twoColorLight, darkKeys);
         if (keys.empty())
         {
            keys = std::move(twoColorLight);
         }
      }
      holdSetupBeforeFirstKey(keys, setup.color);
      holdSetupBeforeFirstKey(darkKeys, setup.dark.value_or(Color{0, 0, 0, 1}));
      if (!keys.empty())
      {
         animation.colors[slot] = std::move(keys);
      }
      if (!darkKeys.empty())
      {
         animation.darkColors[slot] = std::move(darkKeys);
      }
   }
}

// Spine stores a draw order key as the slots that moved and how many places they moved, listed
// in setup order; the other slots fill the free places in setup order.
DrawOrder drawOrderFromOffsets(const OrderedJson& offsets, const Rig& rig)
{
   const int slotCount = static_cast<int>(rig.slots.size());
   DrawOrder order(slotCount, -1);
   std::vector<int> unchanged;
   int original = 0;
   for (const auto& offset : offsets)
   {
      const int slot = rig.findSlot(offset.value("slot", ""));
      const int position = slot + offset.value("offset", 0);
      if ((slot < original) || (position < 0) || (position >= slotCount) || (order[position] != -1))
      {
         return setupDrawOrder(slotCount);  // not a valid key; Spine would reject the file
      }
      while (original < slot)
      {
         unchanged.push_back(original++);
      }
      order[position] = original++;
   }
   while (original < slotCount)
   {
      unchanged.push_back(original++);
   }
   auto next = unchanged.begin();
   for (int& slot : order)
   {
      if (slot == -1)
      {
         slot = *next++;
      }
   }
   return order;
}

void readDrawOrderTimeline(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   const char* name = a.contains("drawOrder") ? "drawOrder" : "draworder";
   for (const auto& k : a.value(name, OrderedJson::array()))
   {
      const DrawOrder order = drawOrderFromOffsets(k.value("offsets", OrderedJson::array()), rig);
      animation.drawOrder.push_back({toFrame(numberOr(k, "time", 0), frameMs), order, {CurveType::Stepped}});
   }
   holdSetupBeforeFirstKey(animation.drawOrder, setupDrawOrder(static_cast<int>(rig.slots.size())));
}

void readEventTimeline(const OrderedJson& a, Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& k : a.value("events", OrderedJson::array()))
   {
      const std::string name = k.value("name", "");
      if (rig.findEvent(name) < 0)
      {
         rig.events.push_back({name, {}, {}});  // Spine needs a definition; files without one still load
      }
      const int event = rig.findEvent(name);
      setKey(animation.events[event], toFrame(numberOr(k, "time", 0), frameMs), readEventValue(k, rig.events[event].defaults));
   }
}

// The mesh `target` pushes, or null when the rig has no such mesh.
const Mesh* deformedMesh(const Rig& rig, const DeformTarget& target)
{
   const std::optional<int> skin = rig.findSkin(target.skin);
   if (!skin || (target.slot < 0))
   {
      return nullptr;
   }
   const RegionAttachment* attachment =
      (*skin == defaultSkin) ? rig.findAttachment(target.slot, target.attachment) : rig.skins[*skin].find(target.slot, target.attachment);
   return ((attachment != nullptr) && attachment->mesh) ? &*attachment->mesh : nullptr;
}

// How many offsets a deform key of `target` holds: its mesh's influences or its path's, or
// nullopt when the rig has neither.
std::optional<int> deformKeyLength(const Rig& rig, const DeformTarget& target)
{
   if (const Mesh* mesh = deformedMesh(rig, target))
   {
      return mesh->influenceCount();
   }
   if (const PathAttachment* path = deformedPath(rig, target))
   {
      return path->influenceCount();
   }
   return std::nullopt;
}

// Spine stores a deform key as floats (x, y per bone influence) from `offset` on; the rest is 0.
VertexOffsets readDeformKey(const OrderedJson& k, int influenceCount)
{
   VertexOffsets offsets(influenceCount);
   const OrderedJson vertices = k.value("vertices", OrderedJson::array());
   const size_t start = k.value("offset", 0);
   for (size_t i = 0; i < vertices.size(); ++i)
   {
      const size_t at = start + i;
      if ((at / 2) < offsets.size())
      {
         ((at % 2) == 0 ? offsets[at / 2].x : offsets[at / 2].y) = vertices[i].get<double>();
      }
   }
   return offsets;
}

void readDeformTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   forEachDeformTimeline(
      a,
      [&](const std::string& skin, const std::string& slot, const std::string& attachment, const OrderedJson& keys)
      {
         const DeformTarget target{skin, rig.findSlot(slot), attachment};
         const std::optional<int> length = deformKeyLength(rig, target);
         if (!length)
         {
            return;
         }
         const int count = *length;
         Keys<VertexOffsets> read = readKeys<VertexOffsets>(
            keys,
            frameMs,
            1,
            [count](const OrderedJson& k, CurveValues& raw)
            {
               raw = {};
               return readDeformKey(k, count);
            }
         );
         holdSetupBeforeFirstKey(read, VertexOffsets{});
         animation.deforms[target] = std::move(read);
      }
   );
}

// The sequence picture a sequence timeline names, or null.
const RegionAttachment* sequencedAttachment(const Rig& rig, const DeformTarget& target)
{
   if ((target.slot < 0) || (target.slot >= static_cast<int>(rig.slots.size())))
   {
      return nullptr;
   }
   const auto skin = std::ranges::find(rig.skins, target.skin, &Skin::name);
   const RegionAttachment* own = (skin != rig.skins.end()) ? skin->find(target.slot, target.attachment) : nullptr;
   const RegionAttachment* attachment = (own != nullptr) ? own : rig.findAttachment(target.slot, target.attachment);
   return ((attachment != nullptr) && attachment->sequence) ? attachment : nullptr;
}

// Spine 4.2's sequence timelines: per key the image, how it plays on and how long each image shows.
void readSequenceTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   for (const auto& [skin, slots] : memberOrEmptyObject(a, "attachments").items())
   {
      for (const auto& [slot, attachments] : slots.items())
      {
         for (const auto& [attachment, timelines] : attachments.items())
         {
            const DeformTarget target{skin, rig.findSlot(slot), attachment};
            if (!timelines.contains("sequence") || (sequencedAttachment(rig, target) == nullptr))
            {
               continue;
            }
            Keys<SequenceKey> keys;
            for (const OrderedJson& k : timelines["sequence"])
            {
               SequenceKey key;
               key.mode = sequenceModeNamed(k.value("mode", "hold"));
               key.index = k.value("index", 0);
               key.delay = numberOr(k, "delay", 0) * millisecondsPerSecond / frameMs;
               setKey(keys, toFrame(numberOr(k, "time", 0), frameMs), key);
            }
            animation.sequences[target] = std::move(keys);
         }
      }
   }
}

// Spine 4.2's physics constraints; absent fields take Spine's defaults.
void readPhysics(const OrderedJson& root, Rig& rig)
{
   if (root.contains("skeleton"))
   {
      rig.referenceScale = numberOr(root["skeleton"], "referenceScale", rig.referenceScale);
   }
   for (const auto& c : root.value("physics", OrderedJson::array()))
   {
      PhysicsConstraintData physics;
      physics.name = c.value("name", "");
      physics.bone = rig.findBone(c.value("bone", ""));
      if (physics.bone < 0)
      {
         continue;
      }
      physics.x = numberOr(c, "x", physics.x);
      physics.y = numberOr(c, "y", physics.y);
      physics.rotate = numberOr(c, "rotate", physics.rotate);
      physics.scaleX = numberOr(c, "scaleX", physics.scaleX);
      physics.shearX = numberOr(c, "shearX", physics.shearX);
      physics.limit = numberOr(c, "limit", physics.limit);
      physics.fps = c.value("fps", physics.fps);
      physics.width = widthModeNamed(c.value(widthKey, ""));
      physics.order = c.value("order", rig.nextConstraintOrder());
      for (size_t p = 0; p < physicsProperties.size(); ++p)
      {
         const PhysicsProperty& property = physicsProperties[p];
         physics.setup.*(property.value) = numberOr(c, property.name, physics.setup.*(property.value));
         physics.isGlobal[p] = c.value(std::string(property.name) + globalSuffix, false);
      }
      rig.physicsConstraints.push_back(physics);
   }
}

// Physics keys by constraint name; the empty name keys every constraint that takes the setting
// from the skeleton.
void readPhysicsTimelines(const OrderedJson& a, const Rig& rig, double frameMs, Animation& animation)
{
   auto readValue = [](const OrderedJson& k, CurveValues& raw)
   {
      raw[0] = numberOr(k, "value", 0);
      return raw[0];
   };
   for (const auto& [constraintName, timelines] : memberOrEmptyObject(a, "physics").items())
   {
      const int constraint = constraintName.empty() ? allPhysicsConstraints : rig.findPhysicsConstraint(constraintName);
      if ((constraint < 0) && !constraintName.empty())
      {
         continue;
      }
      PhysicsTimelines& physics = animation.physics[constraint];
      for (const PhysicsProperty& property : physicsProperties)
      {
         physics.*(property.keys) = readKeys<double>(timelines.value(property.name, OrderedJson::array()), frameMs, 1, readValue);
      }
      for (const auto& k : timelines.value("reset", OrderedJson::array()))
      {
         setKey(physics.resets, toFrame(numberOr(k, "time", 0), frameMs), PhysicsReset{});
      }
   }
}

Animation readAnimation(const std::string& name, const OrderedJson& a, Rig& rig, double frameMs, const AnimationTiming* timing)
{
   Animation animation;
   animation.name = name;
   animation.frameMilliseconds = frameMs;
   readBoneTimelines(a, rig, frameMs, animation);
   readAttachmentTimelines(a, rig, frameMs, animation);
   readIkTimelines(a, rig, frameMs, animation);
   readPathTimelines(a, rig, frameMs, animation);
   readTransformTimelines(a, rig, frameMs, animation);
   readSliderTimelines(a, rig, frameMs, animation);
   readColorTimelines(a, rig, frameMs, animation);
   readDrawOrderTimeline(a, rig, frameMs, animation);
   readEventTimeline(a, rig, frameMs, animation);
   readDeformTimelines(a, rig, frameMs, animation);
   readSequenceTimelines(a, rig, frameMs, animation);
   readPhysicsTimelines(a, rig, frameMs, animation);

   animation.frameCount = std::max(1, animation.lastKeyFrame());
   if (timing != nullptr)
   {
      if (timing->frameCount > 0)
      {
         animation.frameCount = timing->frameCount;
      }
      animation.loopMode = timing->loopMode;
      animation.facesRight = timing->facesRight;
      animation.cell = timing->cell;
   }
   return animation;
}

template <typename Value, typename WriteValue>
OrderedJson writeKeys(const Keys<Value>& keys, double frameMs, WriteValue writeValue)
{
   OrderedJson out = OrderedJson::array();
   for (size_t i = 0; i < keys.size(); ++i)
   {
      OrderedJson k = OrderedJson::object();
      const double time = keyTime(keys[i].frame, frameMs);
      if (time > 0)
      {
         k["time"] = time;
      }
      const std::vector<double> from = writeValue(k, keys[i].value);
      if (i + 1 < keys.size())
      {
         OrderedJson ignored = OrderedJson::object();
         const std::vector<double> to = writeValue(ignored, keys[i + 1].value);
         writeEasing(k, keys[i], {time, keyTime(keys[i + 1].frame, frameMs), from, to});
      }
      out.push_back(k);
   }
   return out;
}

// Bone timelines replace the edited channels and keep any other timeline Spine had there.
void writeBoneTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   const double frameMs = animation.frameMilliseconds;
   OrderedJson bones = OrderedJson::object();
   for (const auto& [bone, t] : animation.bones)
   {
      const std::string& name = rig.bones[bone].name;
      OrderedJson timelines = OrderedJson::object();
      if (a.contains("bones") && a["bones"].contains(name))
      {
         timelines = a["bones"][name];
         timelines.erase("rotate");
         timelines.erase("translate");
         timelines.erase("scale");
         timelines.erase("shear");
      }
      if (!t.rotate.empty())
      {
         timelines["rotate"] = writeKeys(
            t.rotate,
            frameMs,
            [](OrderedJson& k, double v)
            {
               k["value"] = v;
               return std::vector<double>{v};
            }
         );
      }
      auto writeVec = [](OrderedJson& k, Vec2 v)
      {
         k["x"] = v.x;
         k["y"] = v.y;
         return std::vector<double>{v.x, v.y};
      };
      if (!t.translate.empty())
      {
         timelines["translate"] = writeKeys(t.translate, frameMs, writeVec);
      }
      if (!t.scale.empty())
      {
         timelines["scale"] = writeKeys(t.scale, frameMs, writeVec);
      }
      if (!t.shear.empty())
      {
         timelines["shear"] = writeKeys(t.shear, frameMs, writeVec);
      }
      if (!timelines.empty())
      {
         bones[name] = timelines;
      }
   }
   a.erase("bones");
   if (!bones.empty())
   {
      a["bones"] = bones;
   }
}

// Keys of the light colour and the tint black of a slot, together, on every frame either has a
// key, with the easing of the key there (the light colour's where both have one).
Keys<TwoColor> twoColorKeys(const Animation& animation, const SlotData& setup, int slot)
{
   const Keys<Color> none;
   const auto light = animation.colors.find(slot);
   const Keys<Color>& lightKeys = (light != animation.colors.end()) ? light->second : none;
   const Keys<Color>& darkKeys = animation.darkColors.at(slot);
   const Color setupDark = setup.dark.value_or(Color{0, 0, 0, 1});
   Keys<TwoColor> keys;
   for (const Keys<Color>* source : {&darkKeys, &lightKeys})
   {
      for (const Key<Color>& key : *source)
      {
         const TwoColor value{sampleKeys(lightKeys, key.frame).value_or(setup.color), sampleKeys(darkKeys, key.frame).value_or(setupDark)};
         const auto at = std::ranges::lower_bound(keys, key.frame, {}, &Key<TwoColor>::frame);
         if ((at != keys.end()) && (at->frame == key.frame))
         {
            at->curve = key.curve;
            continue;
         }
         keys.insert(at, Key<TwoColor>{key.frame, value, key.curve});
      }
   }
   return keys;
}

// Attachment, colour and two-colour keys replace the original ones; other slot timelines stay,
// except those of slots that are gone.
void writeSlotTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   const double frameMs = animation.frameMilliseconds;
   OrderedJson slots = OrderedJson::object();
   for (const auto& [slotName, timelines] : memberOrEmptyObject(a, "slots").items())
   {
      if (rig.findSlot(slotName) < 0)
      {
         continue;
      }
      slots[slotName] = timelines;
      for (const char* replaced : {"attachment", "rgba", "rgb", "alpha", "color", "rgba2", "rgb2"})
      {
         slots[slotName].erase(replaced);
      }
   }
   for (const auto& [slot, keys] : animation.attachments)
   {
      OrderedJson out = OrderedJson::array();
      for (const auto& key : keys)
      {
         OrderedJson k = OrderedJson::object();
         const double time = keyTime(key.frame, frameMs);
         if (time > 0)
         {
            k["time"] = time;
         }
         k["name"] = key.value ? OrderedJson(*key.value) : OrderedJson(nullptr);
         out.push_back(k);
      }
      slots[rig.slots[slot].name]["attachment"] = out;
   }
   for (const auto& [slot, keys] : animation.darkColors)
   {
      slots[rig.slots[slot].name]["rgba2"] = writeKeys(
         twoColorKeys(animation, rig.slots[slot], slot),
         frameMs,
         [](OrderedJson& k, const TwoColor& c)
         {
            k["light"] = colorHex(c.light);
            k["dark"] = colorHex(c.dark).substr(0, rgbHexDigits);
            return std::vector<double>{c.light.r, c.light.g, c.light.b, c.light.a, c.dark.r, c.dark.g, c.dark.b};
         }
      );
   }
   for (const auto& [slot, keys] : animation.colors)
   {
      if (animation.darkColors.contains(slot))
      {
         continue;  // written with the tint black as two-colour keys
      }
      slots[rig.slots[slot].name]["rgba"] = writeKeys(
         keys,
         frameMs,
         [](OrderedJson& k, const Color& c)
         {
            k["color"] = colorHex(c);
            return std::vector<double>{c.r, c.g, c.b, c.a};
         }
      );
   }
   OrderedJson usedSlots = OrderedJson::object();
   for (const auto& [slotName, timelines] : slots.items())
   {
      // Timelines of a part that was removed or renamed in Rig mode would point at nothing.
      if (!timelines.empty() && (rig.findSlot(slotName) >= 0))
      {
         usedSlots[slotName] = timelines;
      }
   }
   a.erase("slots");
   if (!usedSlots.empty())
   {
      a["slots"] = usedSlots;
   }
}

// Each slot that moved, with how many places, in setup order (see `drawOrderFromOffsets`).
OrderedJson drawOrderOffsets(const DrawOrder& order, const Rig& rig)
{
   const int slotCount = static_cast<int>(rig.slots.size());
   const DrawOrder complete = completeDrawOrder(order, slotCount);
   std::vector<int> positionOf(slotCount);
   for (int position = 0; position < slotCount; ++position)
   {
      positionOf[complete[position]] = position;
   }
   OrderedJson offsets = OrderedJson::array();
   for (int slot = 0; slot < slotCount; ++slot)
   {
      if (positionOf[slot] != slot)
      {
         offsets.push_back(OrderedJson{{"slot", rig.slots[slot].name}, {"offset", positionOf[slot] - slot}});
      }
   }
   return offsets;
}

void writeDrawOrderTimeline(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   a.erase("drawOrder");
   a.erase("draworder");
   if (animation.drawOrder.empty())
   {
      return;
   }
   OrderedJson keys = OrderedJson::array();
   for (const auto& key : animation.drawOrder)
   {
      OrderedJson k = OrderedJson::object();
      const double time = keyTime(key.frame, animation.frameMilliseconds);
      if (time > 0)
      {
         k["time"] = time;
      }
      const OrderedJson offsets = drawOrderOffsets(key.value, rig);
      if (!offsets.empty())
      {
         k["offsets"] = offsets;
      }
      keys.push_back(k);
   }
   a["drawOrder"] = keys;
}

// Writes the fields of an event that differ from `defaults` (an event key leaves out what its
// definition says; a definition leaves out Spine's defaults).
void writeEventValue(OrderedJson& out, const EventValue& value, const EventValue& defaults)
{
   if (value.intValue != defaults.intValue)
   {
      out["int"] = value.intValue;
   }
   if (value.floatValue != defaults.floatValue)
   {
      out["float"] = value.floatValue;
   }
   if (value.stringValue != defaults.stringValue)
   {
      out["string"] = value.stringValue;
   }
   if (value.volume != defaults.volume)
   {
      out["volume"] = value.volume;
   }
   if (value.balance != defaults.balance)
   {
      out["balance"] = value.balance;
   }
}

void writeEventTimeline(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   a.erase("events");
   struct Fired
   {
      int frame;
      int event;
      const EventValue* value;
   };
   std::vector<Fired> fired;
   for (const auto& [event, keys] : animation.events)
   {
      for (const auto& key : keys)
      {
         fired.push_back({key.frame, event, &key.value});
      }
   }
   if (fired.empty())
   {
      return;
   }
   std::ranges::stable_sort(fired, {}, &Fired::frame);
   OrderedJson keys = OrderedJson::array();
   for (const Fired& f : fired)
   {
      OrderedJson k = OrderedJson::object();
      const double time = keyTime(f.frame, animation.frameMilliseconds);
      if (time > 0)
      {
         k["time"] = time;
      }
      k["name"] = rig.events[f.event].name;
      writeEventValue(k, *f.value, rig.events[f.event].defaults);
      keys.push_back(k);
   }
   a["events"] = keys;
}

void writeIkTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   const double frameMs = animation.frameMilliseconds;
   a.erase("ik");
   if (!animation.ik.empty())
   {
      OrderedJson ik = OrderedJson::object();
      for (const auto& [constraint, keys] : animation.ik)
      {
         ik[rig.ikConstraints[constraint].name] = writeKeys(
            keys,
            frameMs,
            [](OrderedJson& k, const IkValue& v)
            {
               k["mix"] = v.mix;
               if (v.softness != 0.0)
               {
                  k["softness"] = v.softness;
               }
               k["bendPositive"] = v.bendPositive;
               if (v.compress)
               {
                  k["compress"] = true;
               }
               if (v.stretch)
               {
                  k["stretch"] = true;
               }
               return std::vector<double>{v.mix, v.softness};
            }
         );
      }
      a["ik"] = ik;
   }
}

void writePhysicsTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   const double frameMs = animation.frameMilliseconds;
   a.erase("physics");
   if (animation.physics.empty())
   {
      return;
   }
   OrderedJson physics = OrderedJson::object();
   for (const auto& [constraint, timelines] : animation.physics)
   {
      OrderedJson out = OrderedJson::object();
      for (const PhysicsProperty& property : physicsProperties)
      {
         const Keys<double>& keys = timelines.*(property.keys);
         if (!keys.empty())
         {
            out[property.name] = writeKeys(
               keys,
               frameMs,
               [](OrderedJson& k, double v)
               {
                  k["value"] = v;
                  return std::vector<double>{v};
               }
            );
         }
      }
      if (!timelines.resets.empty())
      {
         OrderedJson resets = OrderedJson::array();
         for (const Key<PhysicsReset>& reset : timelines.resets)
         {
            resets.push_back({{"time", keyTime(reset.frame, frameMs)}});
         }
         out["reset"] = resets;
      }
      physics[(constraint == allPhysicsConstraints) ? std::string() : rig.physicsConstraints[constraint].name] = out;
   }
   a["physics"] = physics;
}

void writePathTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   const double frameMs = animation.frameMilliseconds;
   a.erase("path");
   if (animation.paths.empty())
   {
      return;
   }
   auto writeNumber = [](OrderedJson& k, double value)
   {
      k["value"] = value;
      return std::vector<double>{value};
   };
   OrderedJson paths = OrderedJson::object();
   for (const auto& [constraint, timelines] : animation.paths)
   {
      OrderedJson out = OrderedJson::object();
      if (!timelines.position.empty())
      {
         out["position"] = writeKeys(timelines.position, frameMs, writeNumber);
      }
      if (!timelines.spacing.empty())
      {
         out["spacing"] = writeKeys(timelines.spacing, frameMs, writeNumber);
      }
      if (!timelines.mix.empty())
      {
         out["mix"] = writeKeys(
            timelines.mix,
            frameMs,
            [](OrderedJson& k, const PathMix& mix)
            {
               k["mixRotate"] = mix.rotate;
               k["mixX"] = mix.x;
               k["mixY"] = mix.y;
               return std::vector<double>{mix.rotate, mix.x, mix.y};
            }
         );
      }
      paths[rig.pathConstraints[constraint].name] = out;
   }
   a["path"] = paths;
}

void writeSliderTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   a.erase("slider");
   if (animation.sliders.empty())
   {
      return;
   }
   // Always written: Spine takes a missing value as 1, for the time too.
   const auto writeNumber = [](double unit)
   {
      return [unit](OrderedJson& k, double value)
      {
         k["value"] = value * unit;
         return std::vector<double>{value * unit};
      };
   };
   OrderedJson sliders = OrderedJson::object();
   for (const auto& [index, timelines] : animation.sliders)
   {
      const SliderConstraintData& slider = rig.sliders[index];
      OrderedJson out = OrderedJson::object();
      if (!timelines.frame.empty())
      {
         out["time"] =
            writeKeys(timelines.frame, animation.frameMilliseconds, writeNumber(slider.played.frameMilliseconds / millisecondsPerSecond));
      }
      if (!timelines.mix.empty())
      {
         out["mix"] = writeKeys(timelines.mix, animation.frameMilliseconds, writeNumber(1));
      }
      sliders[slider.name] = out;
   }
   a["slider"] = sliders;
}

void writeTransformTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   a.erase("transform");
   if (animation.transforms.empty())
   {
      return;
   }
   OrderedJson transforms = OrderedJson::object();
   for (const auto& [constraint, keys] : animation.transforms)
   {
      transforms[rig.transformConstraints[constraint].name] = writeKeys(keys, animation.frameMilliseconds, writeTransformMixKey);
   }
   a["transform"] = transforms;
}

bool holdsNumber(const OrderedJson& out, const char* key, double value)
{
   const auto it = out.find(key);
   return (it != out.end()) && it->is_number() && (std::abs(it->get<double>() - value) <= valueEpsilon);
}

// Numbers the document already holds stay as they are written, so saving changes only what changed.
void writeNumber(OrderedJson& out, const char* key, double value)
{
   if (!holdsNumber(out, key, value))
   {
      out[key] = value;
   }
}

// As above, but a neutral value is left out, as Spine does.
void writeNumber(OrderedJson& out, const char* key, double value, double neutral)
{
   if (std::abs(value - neutral) > valueEpsilon)
   {
      writeNumber(out, key, value);
   }
   else
   {
      out.erase(key);
   }
}

// Spine 4.3's name for a width that follows the length by its volume, or nothing.
void writeKeptVolume(OrderedJson& out, WidthMode width)
{
   if (width == WidthMode::Volume)
   {
      out[widthKey] = widthModeName(width);
   }
   else
   {
      out.erase(widthKey);
   }
}

// The rig's IK constraints by name: new ones (e.g. a hand marked in Rig mode) are added,
// removed ones dropped, and the others keep the fields the editor does not know.
void writeIkSetup(const Rig& rig, OrderedJson& root)
{
   if (!root.contains("ik") && rig.ikConstraints.empty())
   {
      return;
   }
   const auto original = entriesByName(root.value("ik", OrderedJson::array()));
   const IkValue neutral;
   OrderedJson constraints = OrderedJson::array();
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const IkConstraintData& ik = rig.ikConstraints[i];
      OrderedJson out = entryNamed(original, ik.name);
      if (!out.contains("order"))
      {
         out["order"] = i;
      }
      OrderedJson bones = OrderedJson::array();
      for (int bone : ik.bones)
      {
         bones.push_back(rig.bones[bone].name);
      }
      if (out.value("bones", OrderedJson::array()) != bones)
      {
         out["bones"] = bones;
      }
      writeIfChanged(out, "target", rig.bones[ik.target].name, std::string());
      writeIfChanged(out, "mix", ik.setup.mix, neutral.mix);
      writeIfChanged(out, "softness", ik.setup.softness, neutral.softness);
      writeIfChanged(out, "bendPositive", ik.setup.bendPositive, neutral.bendPositive);
      writeIfChanged(out, "compress", ik.setup.compress, neutral.compress);
      writeIfChanged(out, "stretch", ik.setup.stretch, neutral.stretch);
      // "uniform" is what Spine 4.2 can say; only 4.3 knows the kept volume.
      writeIfChanged(out, "uniform", ik.width == WidthMode::Uniform, false);
      writeKeptVolume(out, ik.width);
      constraints.push_back(out);
   }
   root["ik"] = constraints;
}

// The rig's physics constraints by name, keeping the fields the editor does not know.
void writePhysicsSetup(const Rig& rig, OrderedJson& root)
{
   writeIfChanged(root["skeleton"], "referenceScale", rig.referenceScale, Rig{}.referenceScale);
   if (!root.contains("physics") && rig.physicsConstraints.empty())
   {
      return;
   }
   const auto original = entriesByName(root.value("physics", OrderedJson::array()));
   const PhysicsConstraintData neutral;
   OrderedJson constraints = OrderedJson::array();
   for (size_t i = 0; i < rig.physicsConstraints.size(); ++i)
   {
      const PhysicsConstraintData& physics = rig.physicsConstraints[i];
      OrderedJson out = entryNamed(original, physics.name);
      out["order"] = physics.order;
      writeIfChanged(out, "bone", rig.bones[physics.bone].name, std::string());
      writeIfChanged(out, "x", physics.x, neutral.x);
      writeIfChanged(out, "y", physics.y, neutral.y);
      writeIfChanged(out, "rotate", physics.rotate, neutral.rotate);
      writeIfChanged(out, "scaleX", physics.scaleX, neutral.scaleX);
      writeIfChanged(out, "shearX", physics.shearX, neutral.shearX);
      writeIfChanged(out, "limit", physics.limit, neutral.limit);
      writeIfChanged(out, "fps", physics.fps, neutral.fps);
      writeIfChanged(out, widthKey, std::string(widthModeName(physics.width)), std::string(widthModeName(WidthMode::Keep)));
      for (size_t p = 0; p < physicsProperties.size(); ++p)
      {
         const PhysicsProperty& property = physicsProperties[p];
         writeIfChanged(out, property.name, physics.setup.*(property.value), neutral.setup.*(property.value));
         writeIfChanged(out, (std::string(property.name) + globalSuffix).c_str(), physics.isGlobal[p], false);
      }
      constraints.push_back(out);
   }
   root["physics"] = constraints;
}

void writeBones(const Rig& rig, OrderedJson& root)
{
   const auto original = entriesByName(root.value("bones", OrderedJson::array()));
   const bool isInheritNamed = root["skeleton"].value("spine", "") >= firstInheritVersion;
   const char* modeKey = isInheritNamed ? inheritKey : transformKey;
   OrderedJson bones = OrderedJson::array();
   for (const BoneData& b : rig.bones)
   {
      OrderedJson out = entryNamed(original, b.name);
      if (b.parent >= 0)
      {
         out["parent"] = rig.bones[b.parent].name;
      }
      writeNumber(out, "length", b.length, 0);
      writeNumber(out, "x", b.position.x, 0);
      writeNumber(out, "y", b.position.y, 0);
      writeNumber(out, "rotation", b.rotation, 0);
      writeNumber(out, "scaleX", b.scale.x, 1);
      writeNumber(out, "scaleY", b.scale.y, 1);
      writeNumber(out, "shearX", b.shear.x, 0);
      writeNumber(out, "shearY", b.shear.y, 0);
      out.erase(isInheritNamed ? transformKey : inheritKey);
      writeIfChanged(out, modeKey, std::string(transformModeName(b.transform)), std::string(transformModeName(TransformMode::Normal)));
      if (!b.color.empty())
      {
         writeIfChanged(out, "color", b.color, std::string());
      }
      bones.push_back(out);
   }
   root["bones"] = bones;
}

void writeSlots(const Rig& rig, OrderedJson& root)
{
   const auto original = entriesByName(root.value("slots", OrderedJson::array()));
   OrderedJson slots = OrderedJson::array();
   for (const SlotData& s : rig.slots)
   {
      OrderedJson out = entryNamed(original, s.name);
      out["bone"] = rig.bones[s.bone].name;
      if (s.setupAttachment)
      {
         out["attachment"] = *s.setupAttachment;
      }
      else
      {
         out.erase("attachment");
      }
      if (s.dark)
      {
         out["dark"] = colorHex(*s.dark).substr(0, rgbHexDigits);
      }
      else
      {
         out.erase("dark");
      }
      const Color color = out.contains("color") ? parseColor(out["color"], Color{}) : Color{};
      if (!(color == s.color))
      {
         out.erase("color");
         if (!s.color.isWhite())
         {
            out["color"] = colorHex(s.color);
         }
      }
      out.erase("blend");
      if (s.blend != BlendMode::Normal)
      {
         out["blend"] = blendModeName(s.blend);
      }
      slots.push_back(out);
   }
   root["slots"] = slots;
}

OrderedJson& defaultSkinAttachmentsForWriting(OrderedJson& root)
{
   OrderedJson& skins = root["skins"];
   if (skins.is_object())
   {
      return skins[defaultSkinName];  // Spine 3.x
   }
   if (!skins.is_array())
   {
      skins = OrderedJson::array();
   }
   for (auto& skin : skins)
   {
      if (skin.value("name", "") == "default")
      {
         return skin["attachments"];
      }
   }
   skins.push_back(OrderedJson{{"name", "default"}, {"attachments", OrderedJson::object()}});
   return skins.back()["attachments"];
}

bool isPlainBoundingBox(const OrderedJson& attachment)
{
   if (attachment.value("type", "") != "boundingbox")
   {
      return false;
   }
   const size_t values = attachment.value("vertices", OrderedJson::array()).size();
   return !attachment.contains("vertexCount") || (values == attachment["vertexCount"].get<size_t>() * 2);
}

// Writes the rig's bounding boxes into the default skin. Skins lose the entries of slots that
// are gone, and plain bounding boxes that were deleted.
void writeBoundingBoxes(const Rig& rig, OrderedJson& root)
{
   const bool hasBoxes = std::ranges::any_of(rig.slots, [](const SlotData& slot) { return !slot.boundingBoxes.empty(); });
   if (!hasBoxes && !root.contains("skins"))
   {
      return;
   }
   OrderedJson& skin = defaultSkinAttachmentsForWriting(root);
   std::vector<std::string> goneSlots;
   for (auto& [slotName, entries] : skin.items())
   {
      const int slot = rig.findSlot(slotName);
      if (slot < 0)
      {
         goneSlots.push_back(slotName);
         continue;
      }
      std::vector<std::string> deleted;
      for (const auto& [name, attachment] : entries.items())
      {
         if (isPlainBoundingBox(attachment) && (rig.findBoundingBox(slot, name) == nullptr))
         {
            deleted.push_back(name);
         }
      }
      for (const std::string& name : deleted)
      {
         entries.erase(name);
      }
   }
   for (const std::string& name : goneSlots)
   {
      skin.erase(name);
   }
   for (const SlotData& slot : rig.slots)
   {
      for (const BoundingBoxAttachment& box : slot.boundingBoxes)
      {
         OrderedJson& out = skin[slot.name][box.name];
         OrderedJson vertices = OrderedJson::array();
         for (const Vec2& v : box.vertices)
         {
            vertices.push_back(v.x);
            vertices.push_back(v.y);
         }
         out["type"] = "boundingbox";
         out["vertexCount"] = box.vertices.size();
         out["vertices"] = vertices;
      }
   }
}

void eraseEmptyMembers(OrderedJson& object)
{
   for (auto it = object.begin(); it != object.end();)
   {
      it = it->empty() ? object.erase(it) : std::next(it);
   }
}

// Removes from a three-level map (skin, slot, attachment) the entries `isReplaced` picks, and
// whatever is left empty.
template <typename IsReplaced>
void removeDeformEntries(OrderedJson& bySkin, bool isNested, IsReplaced&& isReplaced)
{
   for (auto& [skin, slots] : bySkin.items())
   {
      for (auto& [slot, attachments] : slots.items())
      {
         std::vector<std::string> emptied;
         for (auto& [attachment, timelines] : attachments.items())
         {
            if (!isReplaced(skin, slot, attachment))
            {
               continue;
            }
            if (isNested)
            {
               timelines.erase("deform");
            }
            if (!isNested || timelines.empty())
            {
               emptied.push_back(attachment);
            }
         }
         for (const std::string& attachment : emptied)
         {
            attachments.erase(attachment);
         }
      }
      eraseEmptyMembers(slots);
   }
}

// Drops the file's masks the rig no longer has. Keys that push the corners of such a mask, or of
// one with more or fewer corners now, go too: a game would read them past the mask's corners.
void removeOutdatedClippings(const Rig& rig, OrderedJson& root)
{
   std::set<std::pair<std::string, std::string>> outdated;  // slot and mask
   for (auto& [slotName, entries] : defaultSkinAttachmentsForWriting(root).items())
   {
      const int slot = rig.findSlot(slotName);
      std::vector<std::string> deleted;
      for (const auto& [name, entry] : entries.items())
      {
         if (entry.value("type", "") != "clipping")
         {
            continue;
         }
         const ClippingAttachment* clipping = rig.findClipping(slot, name);
         const size_t cornersBefore = entry.value("vertexCount", entry.value("vertices", OrderedJson::array()).size() / 2);
         if ((clipping == nullptr) || (clipping->points.size() != cornersBefore))
         {
            outdated.emplace(slotName, name);
         }
         if (clipping == nullptr)
         {
            deleted.push_back(name);
         }
      }
      for (const std::string& name : deleted)
      {
         entries.erase(name);
      }
   }
   if (outdated.empty() || !root.contains("animations"))
   {
      return;
   }
   for (auto& [animationName, animation] : root["animations"].items())
   {
      for (const char* group : {"attachments", "deform"})
      {
         if (animation.contains(group))
         {
            removeDeformEntries(
               animation[group],
               std::string(group) == "attachments",
               [&outdated](const std::string& skin, const std::string& slot, const std::string& mask)
               { return (skin == defaultSkinName) && outdated.contains({slot, mask}); }
            );
         }
      }
   }
}

// Writes the rig's masks into the default skin. An entry keeps its other fields (colour), and its
// numbers as written when its outline did not change.
void writeClippings(const Rig& rig, OrderedJson& root)
{
   const bool hasClippings = std::ranges::any_of(rig.slots, [](const SlotData& slot) { return !slot.clippings.empty(); });
   if (!hasClippings && !root.contains("skins"))
   {
      return;
   }
   removeOutdatedClippings(rig, root);
   if (!hasClippings)
   {
      return;
   }
   OrderedJson& skin = defaultSkinAttachmentsForWriting(root);
   for (const SlotData& slot : rig.slots)
   {
      for (const ClippingAttachment& clipping : slot.clippings)
      {
         OrderedJson& out = skin[slot.name][clipping.name];
         if (!out.is_object())
         {
            out = OrderedJson::object();  // a mask made here
         }
         const OrderedJson vertices = out.value("vertices", OrderedJson::array());
         const bool isSame = (out.value("type", "") == "clipping") &&
                             (out.value("vertexCount", vertices.size() / 2) == clipping.points.size()) &&
                             (readInfluences(vertices, clipping.points.size(), slot.bone) == clipping.points);
         out["type"] = "clipping";
         if (clipping.endSlot >= 0)
         {
            out["end"] = rig.slots[clipping.endSlot].name;
         }
         else
         {
            out.erase("end");
         }
         if (!isSame)
         {
            out["vertexCount"] = clipping.points.size();
            out["vertices"] = writtenVertices(clipping.points, slot.bone);
         }
      }
   }
}

// Writes the rig's paths into the default skin, which a rig without paths leaves alone.
void writePaths(const Rig& rig, OrderedJson& root)
{
   const bool hasPaths = std::ranges::any_of(rig.slots, [](const SlotData& slot) { return !slot.paths.empty(); });
   if (hasPaths || root.contains("skins"))
   {
      writePathAttachments(rig, defaultSkin, defaultSkinAttachmentsForWriting(root));
   }
}

// The rig's events; definitions in the file keep their other fields (audio and such).
void writeEventDefinitions(const Rig& rig, OrderedJson& root)
{
   const OrderedJson original = root.value("events", OrderedJson::object());
   OrderedJson events = OrderedJson::object();
   for (const EventData& event : rig.events)
   {
      OrderedJson out = original.value(event.name, OrderedJson::object());
      for (const char* field : {"int", "float", "string", "volume", "balance", "audio"})
      {
         out.erase(field);
      }
      writeEventValue(out, event.defaults, EventValue{});
      if (!event.audio.empty())
      {
         out["audio"] = event.audio;
      }
      events[event.name] = out;
   }
   if (events.empty())
   {
      root.erase("events");
      return;
   }
   root["events"] = events;
}

// A region's placement, or a mesh's (or linked mesh's) points. A link to a mesh that is gone is
// written as a mesh of its own, so Spine can still load the file.
void writePicture(const RegionAttachment& picture, const Rig& rig, int slot, OrderedJson& out)
{
   RegionAttachment written = picture;
   if (written.link && (linkedParent(rig, slot, *written.link) == nullptr) && written.mesh)
   {
      written.link.reset();
   }
   writeMeshFields(written, rig.slots[slot].bone, out);
   writeIfChanged(out, "path", picture.path, std::string());
   if (!picture.mesh && !picture.link)
   {
      writeIfChanged(out, "x", picture.position.x, 0.0);
      writeIfChanged(out, "y", picture.position.y, 0.0);
      writeIfChanged(out, "rotation", picture.rotation, 0.0);
      writeIfChanged(out, "scaleX", picture.scale.x, 1.0);
      writeIfChanged(out, "scaleY", picture.scale.y, 1.0);
   }
   writeNumber(out, "width", picture.width);
   writeNumber(out, "height", picture.height);
   if (!picture.sequence)
   {
      out.erase("sequence");
      return;
   }
   OrderedJson& sequence = out["sequence"];
   if (!sequence.is_object())
   {
      sequence = OrderedJson::object();
   }
   sequence["count"] = picture.sequence->count;
   writeIfChanged(sequence, "start", picture.sequence->start, 1);
   writeIfChanged(sequence, "digits", picture.sequence->digits, 0);
   writeIfChanged(sequence, "setup", picture.sequence->setupIndex, 0);
}

// Regions and meshes come from the rig; other kinds (bounding boxes, clipping) are kept as they are.
void writeDefaultSkin(const Rig& rig, OrderedJson& root)
{
   OrderedJson& attachments = defaultSkinAttachmentsForWriting(root);
   if (!attachments.is_object())
   {
      attachments = OrderedJson::object();
   }
   for (auto it = attachments.begin(); it != attachments.end();)
   {
      it = (rig.findSlot(it.key()) < 0) ? attachments.erase(it) : std::next(it);
   }
   for (int index = 0; index < static_cast<int>(rig.slots.size()); ++index)
   {
      const SlotData& slot = rig.slots[index];
      OrderedJson& entries = attachments[slot.name];
      if (!entries.is_object())
      {
         entries = OrderedJson::object();
      }
      for (auto it = entries.begin(); it != entries.end();)
      {
         const bool isInRig = std::ranges::any_of(slot.attachments, [&it](const RegionAttachment& r) { return r.name == it.key(); });
         it = (isPictureAttachment(*it) && !isInRig) ? entries.erase(it) : std::next(it);
      }
      for (const RegionAttachment& region : slot.attachments)
      {
         OrderedJson& out = entries[region.name];
         if (!out.is_object())
         {
            out = OrderedJson::object();
         }
         writePicture(region, rig, index, out);
      }
   }
}

// The attachments of a non-default skin: the file's own entries in their order, region, mesh
// and path entries updated or dropped as the skin has them, new ones added at the end. Entries
// this editor does not handle (bounding boxes, clipping) stay as they are.
OrderedJson writeSkinAttachments(int skinIndex, const Rig& rig, const OrderedJson& original)
{
   const Skin& skin = rig.skins[skinIndex];
   OrderedJson out = OrderedJson::object();
   for (const auto& [slotName, entries] : original.items())
   {
      const int slot = rig.findSlot(slotName);
      for (const auto& [name, entry] : entries.items())
      {
         const bool isKept = (slot < 0) || !isPictureAttachment(entry) || (skin.find(slot, name) != nullptr);
         if (isKept)
         {
            out[slotName][name] = entry;
         }
      }
   }
   for (const SkinAttachment& entry : skin.attachments)
   {
      OrderedJson& region = out[rig.slots[entry.slot].name][entry.attachment.name];
      if (!region.is_object())
      {
         region = OrderedJson::object();
      }
      writePicture(entry.attachment, rig, entry.slot, region);
   }
   writePathAttachments(rig, skinIndex, out);
   return out;
}

// Writes the rig's other skins after the default one, which stays as the file has it. A file
// without other skins, before and after, is left untouched.
void writeSkins(const Rig& rig, OrderedJson& root)
{
   std::map<std::string, OrderedJson> originalAttachments;
   forEachSkin(root, [&](const std::string& name, const OrderedJson& attachments) { originalAttachments[name] = attachments; });
   const bool hadOtherSkins = std::ranges::any_of(originalAttachments, [](const auto& entry) { return entry.first != defaultSkinName; });
   if (rig.skins.empty() && !hadOtherSkins)
   {
      return;
   }
   const bool isSpine3 = root.contains("skins") && root["skins"].is_object();
   if (isSpine3)
   {
      // Names map to attachments.
      OrderedJson skins = OrderedJson::object();
      skins[defaultSkinName] = originalAttachments.contains(defaultSkinName) ? originalAttachments[defaultSkinName] : OrderedJson::object();
      for (size_t skin = 0; skin < rig.skins.size(); ++skin)
      {
         const std::string& name = rig.skins[skin].name;
         skins[name] = writeSkinAttachments(static_cast<int>(skin), rig, originalAttachments[name]);
      }
      root["skins"] = skins;
      return;
   }
   // Spine 4: a list of skins with their names; a skin may also hold bones and constraints, which stay.
   std::map<std::string, OrderedJson> originalSkins;
   for (const auto& skin : root.value("skins", OrderedJson::array()))
   {
      originalSkins[skin.value("name", "")] = skin;
   }
   auto originalOrNew = [&originalSkins](const std::string& name)
   { return originalSkins.contains(name) ? originalSkins[name] : OrderedJson{{"name", name}}; };
   OrderedJson skins = OrderedJson::array();
   skins.push_back(originalOrNew(defaultSkinName));
   for (size_t skin = 0; skin < rig.skins.size(); ++skin)
   {
      OrderedJson out = originalOrNew(rig.skins[skin].name);
      out["attachments"] = writeSkinAttachments(static_cast<int>(skin), rig, memberOrEmptyObject(out, "attachments"));
      skins.push_back(out);
   }
   root["skins"] = skins;
}

void writeDeformKey(OrderedJson& k, const VertexOffsets& offsets)
{
   std::vector<double> floats;
   for (const Vec2& offset : offsets)
   {
      floats.push_back(offset.x);
      floats.push_back(offset.y);
   }
   auto isPushed = [](double value) { return std::abs(value) > valueEpsilon; };
   const auto first = std::ranges::find_if(floats, isPushed);
   if (first == floats.end())
   {
      return;  // no vertices: the setup mesh
   }
   const auto last = std::ranges::find_if(floats.rbegin(), floats.rend(), isPushed).base();
   if (first != floats.begin())
   {
      k["offset"] = first - floats.begin();
   }
   k["vertices"] = std::vector<double>(first, last);
}

// Which way deform timelines are stored: Spine 4.1 nests them under "attachments", older
// versions keep a "deform" map.
enum class DeformLayout
{
   Attachments,
   Deform
};

DeformLayout deformLayoutOf(const OrderedJson& root)
{
   const std::string version = root.contains("skeleton") ? root["skeleton"].value("spine", "") : "";
   const bool isOld = version.starts_with("3.") || version.starts_with("4.0");
   return isOld ? DeformLayout::Deform : DeformLayout::Attachments;
}
// Deform keys of the rig's meshes and paths replace the original ones; timelines of attachments the
// rig does not hold stay, except those of slots that are gone.
void writeDeformTimelines(const Animation& animation, const Rig& rig, DeformLayout layout, OrderedJson& a)
{
   auto isReplaced = [&rig](const std::string& skin, const std::string& slot, const std::string& attachment)
   {
      const int index = rig.findSlot(slot);
      return (index < 0) || deformKeyLength(rig, {skin, index, attachment}).has_value();
   };
   for (const char* group : {"attachments", "deform"})
   {
      if (a.contains(group))
      {
         removeDeformEntries(a[group], std::string(group) == "attachments", isReplaced);
      }
   }
   for (const auto& [target, keys] : animation.deforms)
   {
      if (keys.empty() || !deformKeyLength(rig, target))
      {
         continue;
      }
      const OrderedJson written = writeKeys(
         keys,
         animation.frameMilliseconds,
         [](OrderedJson& k, const VertexOffsets& offsets)
         {
            writeDeformKey(k, offsets);
            return std::vector<double>{0.0};
         }
      );
      const std::string& slot = rig.slots[target.slot].name;
      if (layout == DeformLayout::Deform)
      {
         a["deform"][target.skin][slot][target.attachment] = written;
      }
      else
      {
         a["attachments"][target.skin][slot][target.attachment]["deform"] = written;
      }
   }
   for (const char* group : {"attachments", "deform"})
   {
      if (a.contains(group))
      {
         eraseEmptyMembers(a[group]);
         if (a[group].empty())
         {
            a.erase(group);
         }
      }
   }
}

// Sequence keys of the rig's sequence pictures replace the original ones; others stay, except
// those of slots that are gone.
void writeSequenceTimelines(const Animation& animation, const Rig& rig, OrderedJson& a)
{
   if (a.contains("attachments"))
   {
      for (auto& [skin, slots] : a["attachments"].items())
      {
         for (auto& [slot, attachments] : slots.items())
         {
            for (auto& [attachment, timelines] : attachments.items())
            {
               const int index = rig.findSlot(slot);
               if ((index < 0) || (sequencedAttachment(rig, {skin, index, attachment}) != nullptr))
               {
                  timelines.erase("sequence");
               }
            }
         }
      }
   }
   for (const auto& [target, keys] : animation.sequences)
   {
      if (keys.empty() || (sequencedAttachment(rig, target) == nullptr))
      {
         continue;
      }
      OrderedJson written = OrderedJson::array();
      for (const Key<SequenceKey>& key : keys)
      {
         OrderedJson k = OrderedJson::object();
         const double time = keyTime(key.frame, animation.frameMilliseconds);
         if (time > 0)
         {
            k["time"] = time;
         }
         if (key.value.mode != SequenceMode::Hold)
         {
            k["mode"] = sequenceModeName(key.value.mode);
         }
         if (key.value.index != 0)
         {
            k["index"] = key.value.index;
         }
         const double delay = roundedTime(key.value.delay * animation.frameMilliseconds / millisecondsPerSecond);
         if (delay != 0)
         {
            k["delay"] = delay;
         }
         written.push_back(k);
      }
      a["attachments"][target.skin][rig.slots[target.slot].name][target.attachment]["sequence"] = written;
   }
   if (a.contains("attachments"))
   {
      eraseEmptyMembers(a["attachments"]);
      if (a["attachments"].empty())
      {
         a.erase("attachments");
      }
   }
}

OrderedJson writeAnimation(const Animation& animation, const Rig& rig, DeformLayout deformLayout, const OrderedJson& original)
{
   OrderedJson a = original.is_object() ? original : OrderedJson::object();
   writeBoneTimelines(animation, rig, a);
   writeSlotTimelines(animation, rig, a);
   writeIkTimelines(animation, rig, a);
   writePathTimelines(animation, rig, a);
   writeTransformTimelines(animation, rig, a);
   writeSliderTimelines(animation, rig, a);
   writeDrawOrderTimeline(animation, rig, a);
   writeEventTimeline(animation, rig, a);
   writeDeformTimelines(animation, rig, deformLayout, a);
   writeSequenceTimelines(animation, rig, a);
   writePhysicsTimelines(animation, rig, a);
   return a;
}
}  // namespace

SpineLoadResult loadSpineJson(const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings)
{
   SpineLoadResult result;
   std::ifstream in(path);
   if (!in)
   {
      result.error = "Cannot open " + path.string();
      return result;
   }
   OrderedJson root = OrderedJson::parse(in, nullptr, false);
   if (root.is_discarded() || !root.is_object() || !root.contains("bones"))
   {
      result.error = path.string() + " is not a Spine skeleton (JSON with bones)";
      return result;
   }
   return spineDocumentFrom(std::move(root), path, timings);
}

SpineLoadResult
spineDocumentFrom(OrderedJson root, const std::filesystem::path& path, const std::map<std::string, AnimationTiming>& timings)
{
   SpineLoadResult result;
   SpineDocument& doc = result.document;
   toConstraintLists(root);
   readBones(root, doc.rig);
   readSlots(root, doc.rig);
   readSkins(root, doc.rig);
   readIk(root, doc.rig);
   readPathConstraints(root, doc.rig);
   readTransformConstraints(root, doc.rig);
   readEventDefinitions(root, doc.rig);
   readPhysics(root, doc.rig);
   doc.skeletonFps = inferFrameRate(root);

   const std::string images = root.contains("skeleton") ? root["skeleton"].value("images", "") : "";
   doc.imagesFolder = std::filesystem::absolute(path.parent_path() / (images.empty() ? std::string("images") : images)).lexically_normal();
   // Without a folder of their own, Spine's sounds are named from the skeleton's folder.
   const std::string sounds = root.contains("skeleton") ? root["skeleton"].value("audio", "") : "";
   doc.soundsFolder = std::filesystem::absolute(path.parent_path() / sounds).lexically_normal();

   const auto timingOf = [&](const std::string& name)
   {
      const auto timing = timings.find(name);
      return (timing != timings.end()) ? &timing->second : nullptr;
   };
   const auto frameMsOf = [&](const std::string& name)
   {
      const AnimationTiming* t = timingOf(name);
      return ((t != nullptr) && (t->frameMilliseconds > 0)) ? t->frameMilliseconds : millisecondsPerSecond / doc.skeletonFps;
   };
   readSliders(root, doc.rig, frameMsOf);
   for (const auto& [name, a] : memberOrEmptyObject(root, "animations").items())
   {
      doc.animations.push_back(readAnimation(name, a, doc.rig, frameMsOf(name), timingOf(name)));
   }
   syncSliders(doc.rig, doc.animations);
   doc.original = std::move(root);
   result.ok = true;
   return result;
}

OrderedJson toSpineJson(const SpineDocument& document)
{
   OrderedJson root = document.original.is_object() ? document.original : OrderedJson::object();
   const Rig& rig = document.rig;

   if (!root["skeleton"].contains("spine"))
   {
      root["skeleton"]["spine"] = writtenSpineVersion;
   }
   if (!rig.physicsConstraints.empty() && (root["skeleton"]["spine"].get<std::string>() < physicsSpineVersion))
   {
      root["skeleton"]["spine"] = physicsSpineVersion;
   }
   if (!rig.sliders.empty() && !keepsConstraintsInOneList(root["skeleton"]["spine"].get<std::string>()))
   {
      root["skeleton"]["spine"] = std::string(firstSingleListVersion) + ".00";  // older ones have no sliders
   }
   root["skeleton"]["fps"] = document.skeletonFps;

   writeBones(rig, root);
   writeSlots(rig, root);
   writeDefaultSkin(rig, root);
   writeIkSetup(rig, root);
   writePhysicsSetup(rig, root);
   writeSkins(rig, root);
   writeBoundingBoxes(rig, root);
   writeClippings(rig, root);
   writePaths(rig, root);
   writePathConstraints(rig, root);
   writeTransformConstraints(rig, root);
   writeSliders(rig, root);
   writeConstraintOrder(rig, root);
   writeEventDefinitions(rig, root);

   OrderedJson animations = OrderedJson::object();
   const OrderedJson originalAnimations = root.value("animations", OrderedJson::object());
   for (const Animation& animation : document.animations)
   {
      const OrderedJson original = originalAnimations.value(animation.name, OrderedJson::object());
      animations[animation.name] = writeAnimation(animation, rig, deformLayoutOf(root), original);
   }
   root["animations"] = animations;
   if (keepsConstraintsInOneList(root["skeleton"].value("spine", "")))
   {
      toSingleConstraintList(root);
   }
   return root;
}

bool saveSpineJson(const SpineDocument& document, const std::filesystem::path& path)
{
   std::ofstream out(path);
   if (!out)
   {
      return false;
   }
   out << toSpineJson(document).dump(1) << '\n';
   return static_cast<bool>(out);
}
