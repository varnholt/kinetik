#include "io/spine_binary.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>

#include "io/byte_reader.h"

using OrderedJson = nlohmann::ordered_json;

namespace
{
// The binary layout changes with every minor Spine version; this is the one of Spine 4.2.
constexpr std::string_view binaryVersionPrefix = "4.2";
constexpr const char* writtenBinaryVersion = "4.2.00";
constexpr const char* defaultSkinName = "default";

// Values a Spine file leaves out when they are the default.
constexpr double defaultReferenceScale = 100;
constexpr double defaultPhysicsLimit = 5000;
constexpr double defaultPhysicsStrength = 100;
constexpr int defaultPhysicsFps = 60;
constexpr int maxPhysicsFps = 255;  // stored in one byte
constexpr uint32_t white = 0xffffffff;
constexpr uint32_t noDarkColor = 0xffffffff;
constexpr uint32_t defaultBoneColor = 0x9b9b9bff;
constexpr uint32_t defaultSkinColor = 0xfe9e4fff;
constexpr uint32_t defaultBoundingBoxColor = 0x60f000ff;
constexpr uint32_t defaultPathColor = 0xff7f00ff;
constexpr uint32_t defaultPointColor = 0xf1f100ff;
constexpr uint32_t defaultClippingColor = 0xce3a3aff;
constexpr double colorByteScale = 255.0;
constexpr size_t handlesPerCurve = 4;  // cx1, cy1, cx2, cy2
constexpr int sequenceModeBits = 4;    // a sequence key holds its index above its mode
constexpr uint32_t sequenceModeMask = (1u << sequenceModeBits) - 1;

// Enumerations, in the order Spine numbers them.
constexpr std::array<const char*, 5> inheritNames{"normal", "onlyTranslation", "noRotationOrReflection", "noScale", "noScaleOrReflection"};
constexpr std::array<const char*, 4> blendNames{"normal", "additive", "multiply", "screen"};
constexpr std::array<const char*, 2> positionModeNames{"fixed", "percent"};
constexpr std::array<const char*, 4> spacingModeNames{"length", "fixed", "percent", "proportional"};
constexpr std::array<const char*, 3> rotateModeNames{"tangent", "chain", "chainScale"};
constexpr std::array<const char*, 7> sequenceModeNames{"hold", "once", "loop", "pingpong", "onceReverse", "loopReverse", "pingpongReverse"};
constexpr std::array<const char*, 7> attachmentTypeNames{"region", "boundingbox", "mesh", "linkedmesh", "path", "point", "clipping"};

enum AttachmentType : uint8_t
{
   Region,
   BoundingBox,
   Mesh,
   LinkedMesh,
   Path,
   Point,
   Clipping
};

constexpr uint8_t attachmentTypeMask = 0b111;
constexpr uint8_t attachmentHasName = 8;

enum CurveType : uint8_t
{
   Linear,
   Stepped,
   Bezier
};

constexpr uint8_t slotAttachmentTimeline = 0;
constexpr uint8_t slotAlphaTimeline = 5;
constexpr uint8_t boneInheritTimeline = 10;
constexpr uint8_t deformTimeline = 0;
constexpr uint8_t sequenceTimeline = 1;
constexpr uint8_t physicsResetTimeline = 8;

// A value of a timeline key, with the value Spine assumes when the key leaves it out: a number,
// or the value of an earlier field (a transform constraint's mixY follows its mixX).
struct ValueField
{
   const char* name;
   double fallback = 0;
   int fallbackField = -1;
};

struct ValueTimeline
{
   const char* name;
   uint8_t type;
   std::vector<ValueField> fields;
};

const std::vector<ValueTimeline>& boneTimelines()
{
   static const std::vector<ValueTimeline> timelines{
      {"rotate", 0, {{"value"}}},
      {"translate", 1, {{"x"}, {"y"}}},
      {"translatex", 2, {{"value"}}},
      {"translatey", 3, {{"value"}}},
      {"scale", 4, {{"x", 1}, {"y", 1}}},
      {"scalex", 5, {{"value", 1}}},
      {"scaley", 6, {{"value", 1}}},
      {"shear", 7, {{"x"}, {"y"}}},
      {"shearx", 8, {{"value"}}},
      {"sheary", 9, {{"value"}}},
   };
   return timelines;
}

const std::vector<ValueTimeline>& pathTimelines()
{
   static const std::vector<ValueTimeline> timelines{
      {"position", 0, {{"value"}}},
      {"spacing", 1, {{"value"}}},
      {"mix", 2, {{"mixRotate", 1}, {"mixX", 1}, {"mixY", 1, 1}}},
   };
   return timelines;
}

const std::vector<ValueTimeline>& physicsTimelines()
{
   static const std::vector<ValueTimeline> timelines{
      {"inertia", 0, {{"value"}}},
      {"strength", 1, {{"value"}}},
      {"damping", 2, {{"value"}}},
      {"mass", 4, {{"value"}}},
      {"wind", 5, {{"value"}}},
      {"gravity", 6, {{"value"}}},
      {"mix", 7, {{"value"}}},
   };
   return timelines;
}

const std::vector<ValueField>& transformMixFields()
{
   static const std::vector<ValueField> fields{
      {"mixRotate", 1}, {"mixX", 1}, {"mixY", 1, 1}, {"mixScaleX", 1}, {"mixScaleY", 1, 3}, {"mixShearY", 1}
   };
   return fields;
}

// A colour of a slot colour key: "rrggbbaa" (4 components) or "rrggbb" (3).
struct ColorPart
{
   const char* name;
   int components;
};

struct ColorTimeline
{
   const char* name;
   uint8_t type;
   std::vector<ColorPart> parts;
};

const std::vector<ColorTimeline>& colorTimelines()
{
   static const std::vector<ColorTimeline> timelines{
      {"rgba", 1, {{"color", 4}}},
      {"rgb", 2, {{"color", 3}}},
      {"rgba2", 3, {{"light", 4}, {"dark", 3}}},
      {"rgb2", 4, {{"light", 3}, {"dark", 3}}},
   };
   return timelines;
}

size_t componentCount(const ColorTimeline& timeline)
{
   size_t count = 0;
   for (const ColorPart& part : timeline.parts)
   {
      count += static_cast<size_t>(part.components);
   }
   return count;
}

template <typename Timeline>
const Timeline* findByType(const std::vector<Timeline>& timelines, uint8_t type)
{
   for (const Timeline& timeline : timelines)
   {
      if (timeline.type == type)
      {
         return &timeline;
      }
   }
   return nullptr;
}

template <typename Timeline>
const Timeline* findByName(const std::vector<Timeline>& timelines, const std::string& name)
{
   for (const Timeline& timeline : timelines)
   {
      if (name == timeline.name)
      {
         return &timeline;
      }
   }
   return nullptr;
}

class FormatError : public std::runtime_error
{
public:
   using std::runtime_error::runtime_error;
};

template <size_t count>
const char* enumName(const std::array<const char*, count>& names, uint32_t index, const char* what)
{
   if (index >= count)
   {
      throw FormatError(std::string("an unknown ") + what);
   }
   return names[index];
}

template <size_t count>
uint8_t enumIndex(const std::array<const char*, count>& names, const std::string& name, const char* what)
{
   for (size_t i = 0; i < count; ++i)
   {
      if (name == names[i])
      {
         return static_cast<uint8_t>(i);
      }
   }
   throw FormatError(std::string("an unknown ") + what + " " + name);
}

// The shortest decimal that reads back as the stored float, so a file shows 0.6 and not
// 0.60000002384185791.
double cleanNumber(float value)
{
   std::array<char, 32> text{};
   std::to_chars(text.data(), text.data() + text.size() - 1, value);
   return std::strtod(text.data(), nullptr);
}

std::string hexColor(uint32_t value, int components)
{
   constexpr const char* digits = "0123456789abcdef";
   std::string text;
   for (int byte = components - 1; byte >= 0; --byte)
   {
      const uint32_t b = (value >> (8 * byte)) & 0xff;
      text += digits[b >> 4];
      text += digits[b & 0xf];
   }
   return text;
}

// "rrggbbaa" as 0xrrggbbaa; "rrggbb" read as rgba gets an opaque alpha.
uint32_t parseColor(const std::string& text, int components)
{
   uint32_t value = 0;
   for (int byte = 0; byte < components; ++byte)
   {
      const size_t at = static_cast<size_t>(byte) * 2;
      uint32_t b = 0xff;
      if ((at + 2) <= text.size())
      {
         std::from_chars(text.data() + at, text.data() + at + 2, b, 16);
      }
      value = (value << 8) | (b & 0xff);
   }
   return value;
}

std::array<uint8_t, 4> colorBytes(uint32_t value, int components)
{
   std::array<uint8_t, 4> bytes{};
   for (int i = 0; i < components; ++i)
   {
      bytes[static_cast<size_t>(i)] = static_cast<uint8_t>((value >> (8 * (components - 1 - i))) & 0xff);
   }
   return bytes;
}

// Reads the numbers and strings of a binary skeleton.
class BinaryInput
{
public:
   explicit BinaryInput(std::span<const uint8_t> bytes) : _reader(bytes, ByteReader::Order::BigEndian)
   {
   }

   uint8_t byte()
   {
      return _reader.u8();
   }

   bool flag()
   {
      return byte() != 0;
   }

   uint32_t int32()
   {
      return _reader.u32();
   }

   uint64_t int64()
   {
      const uint64_t high = _reader.u32();
      return (high << 32) | _reader.u32();
   }

   float number()
   {
      return std::bit_cast<float>(_reader.u32());
   }

   // Seven bits per byte, low bits first; the top bit says another byte follows.
   uint32_t varint()
   {
      constexpr int maxShift = 28;
      uint32_t result = 0;
      for (int shift = 0; shift <= maxShift; shift += 7)
      {
         const uint8_t b = byte();
         result |= static_cast<uint32_t>(b & 0x7f) << shift;
         if ((b & 0x80) == 0)
         {
            break;
         }
      }
      return result;
   }

   int32_t signedVarint()
   {
      const uint32_t value = varint();
      return static_cast<int32_t>((value >> 1) ^ (0u - (value & 1)));
   }

   // How many entries follow. Each takes at least a byte, so more than the bytes left is damage.
   size_t count()
   {
      const uint32_t value = varint();
      if (value > remaining())
      {
         throw FormatError("the file ends early");
      }
      return value;
   }

   size_t index(size_t size, const char* what)
   {
      const uint32_t value = varint();
      if (value >= size)
      {
         throw FormatError(std::string("a ") + what + " that does not exist");
      }
      return value;
   }

   std::optional<std::string> text()
   {
      const uint32_t length = varint();
      if (length == 0)
      {
         return std::nullopt;
      }
      if ((length - 1) > remaining())
      {
         throw FormatError("the file ends early");
      }
      return _reader.text(length - 1);
   }

   // A string of the file's string table.
   std::optional<std::string> textRef()
   {
      const uint32_t index = varint();
      if (index == 0)
      {
         return std::nullopt;
      }
      if (index > _strings.size())
      {
         throw FormatError("a name that is not in the file's list of names");
      }
      return _strings[index - 1];
   }

   void readStringTable()
   {
      const size_t count = this->count();
      for (size_t i = 0; i < count; ++i)
      {
         _strings.push_back(text().value_or(""));
      }
   }

   bool hasFailed() const
   {
      return _reader.hasFailed();
   }

private:
   size_t remaining() const
   {
      return _reader.size() - _reader.position();
   }

   ByteReader _reader;
   std::vector<std::string> _strings;
};

// Writes the numbers and strings of a binary skeleton.
class BinaryOutput
{
public:
   void byte(uint8_t value)
   {
      _bytes.push_back(value);
   }

   void flag(bool value)
   {
      byte(value ? 1 : 0);
   }

   void int32(uint32_t value)
   {
      for (int shift = 24; shift >= 0; shift -= 8)
      {
         byte(static_cast<uint8_t>(value >> shift));
      }
   }

   void int64(uint64_t value)
   {
      int32(static_cast<uint32_t>(value >> 32));
      int32(static_cast<uint32_t>(value));
   }

   // -0 is written as 0: the same to Spine, and a file read and written again stays the same.
   void number(double value)
   {
      const auto single = static_cast<float>(value);
      int32(std::bit_cast<uint32_t>((single == 0) ? 0.0f : single));
   }

   void varint(uint32_t value)
   {
      while (value >= 0x80)
      {
         byte(static_cast<uint8_t>((value & 0x7f) | 0x80));
         value >>= 7;
      }
      byte(static_cast<uint8_t>(value));
   }

   void signedVarint(int32_t value)
   {
      const auto bits = static_cast<uint32_t>(value);
      varint((bits << 1) ^ (0u - (bits >> 31)));
   }

   void text(const std::optional<std::string>& value)
   {
      if (!value)
      {
         varint(0);
         return;
      }
      varint(static_cast<uint32_t>(value->size() + 1));
      _bytes.insert(_bytes.end(), value->begin(), value->end());
   }

   void append(const BinaryOutput& other)
   {
      _bytes.insert(_bytes.end(), other._bytes.begin(), other._bytes.end());
   }

   const std::vector<uint8_t>& bytes() const
   {
      return _bytes;
   }

private:
   std::vector<uint8_t> _bytes;
};

// Sets a member unless it holds the value Spine assumes when it is missing.
void putNumber(OrderedJson& object, const char* key, float value, double fallback)
{
   if (value != static_cast<float>(fallback))
   {
      object[key] = cleanNumber(value);
   }
}

OrderedJson keyAt(float time)
{
   OrderedJson key = OrderedJson::object();
   putNumber(key, "time", time, 0);
   return key;
}

// Turns a binary skeleton into the Spine JSON document it stands for.
class BinaryToJson
{
public:
   explicit BinaryToJson(std::span<const uint8_t> bytes) : _in(bytes)
   {
   }

   OrderedJson read()
   {
      readSkeleton();
      _in.readStringTable();
      readBones();
      readSlots();
      readIk();
      readTransforms();
      readPaths();
      readPhysics();
      readSkins();
      readEvents();
      readAnimations();
      if (_in.hasFailed())
      {
         throw FormatError("the file ends early");
      }
      return std::move(_root);
   }

private:
   struct EventData
   {
      int32_t intValue = 0;
      float floatValue = 0;
      std::string stringValue;
      bool hasAudio = false;
      float volume = 1;
      float balance = 0;
   };

   std::string name()
   {
      return _in.text().value_or("");
   }

   void readSkeleton()
   {
      const uint64_t hash = _in.int64();
      const std::optional<std::string> version = _in.text();
      if (!version || !version->starts_with(binaryVersionPrefix))
      {
         throw FormatError(
            "it is a binary skeleton of Spine " + version.value_or("(unknown)") +
            "; Kinetik reads binary skeletons of Spine 4.2 "
            "(export JSON from Spine for other versions)"
         );
      }
      OrderedJson skeleton = OrderedJson::object();
      if (hash != 0)
      {
         skeleton["hash"] = std::to_string(hash);
      }
      skeleton["spine"] = *version;
      skeleton["x"] = cleanNumber(_in.number());
      skeleton["y"] = cleanNumber(_in.number());
      skeleton["width"] = cleanNumber(_in.number());
      skeleton["height"] = cleanNumber(_in.number());
      putNumber(skeleton, "referenceScale", _in.number(), defaultReferenceScale);
      _hasNonessential = _in.flag();
      if (_hasNonessential)
      {
         skeleton["fps"] = cleanNumber(_in.number());
         if (const auto images = _in.text())
         {
            skeleton["images"] = *images;
         }
         if (const auto audio = _in.text())
         {
            skeleton["audio"] = *audio;
         }
      }
      _root["skeleton"] = skeleton;
   }

   void readBones()
   {
      OrderedJson bones = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson bone = OrderedJson::object();
         bone["name"] = name();
         if (i > 0)
         {
            bone["parent"] = _bones[_in.index(i, "parent bone")];
         }
         const float rotation = _in.number();
         const float x = _in.number();
         const float y = _in.number();
         const float scaleX = _in.number();
         const float scaleY = _in.number();
         const float shearX = _in.number();
         const float shearY = _in.number();
         putNumber(bone, "length", _in.number(), 0);
         putNumber(bone, "rotation", rotation, 0);
         putNumber(bone, "x", x, 0);
         putNumber(bone, "y", y, 0);
         putNumber(bone, "scaleX", scaleX, 1);
         putNumber(bone, "scaleY", scaleY, 1);
         putNumber(bone, "shearX", shearX, 0);
         putNumber(bone, "shearY", shearY, 0);
         const uint8_t inherit = _in.byte();
         if (inherit != 0)
         {
            bone["inherit"] = enumName(inheritNames, inherit, "bone inherit mode");
         }
         if (_in.flag())
         {
            bone["skin"] = true;
         }
         if (_hasNonessential)
         {
            const uint32_t color = _in.int32();
            if (color != defaultBoneColor)
            {
               bone["color"] = hexColor(color, 4);
            }
            if (const auto icon = _in.text())
            {
               bone["icon"] = *icon;
            }
            if (!_in.flag())
            {
               bone["visible"] = false;
            }
         }
         _bones.push_back(bone["name"].get<std::string>());
         bones.push_back(std::move(bone));
      }
      _root["bones"] = bones;
   }

   void readSlots()
   {
      OrderedJson slots = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson slot = OrderedJson::object();
         slot["name"] = name();
         slot["bone"] = _bones[_in.index(_bones.size(), "slot bone")];
         const uint32_t color = _in.int32();
         if (color != white)
         {
            slot["color"] = hexColor(color, 4);
         }
         const uint32_t dark = _in.int32();
         if (dark != noDarkColor)
         {
            slot["dark"] = hexColor(dark, 3);
         }
         if (const auto attachment = _in.textRef())
         {
            slot["attachment"] = *attachment;
         }
         const uint32_t blend = _in.varint();
         if (blend != 0)
         {
            slot["blend"] = enumName(blendNames, blend, "blend mode");
         }
         if (_hasNonessential && !_in.flag())
         {
            slot["visible"] = false;
         }
         _slots.push_back(slot["name"].get<std::string>());
         slots.push_back(std::move(slot));
      }
      if (!slots.empty())
      {
         _root["slots"] = slots;
      }
   }

   OrderedJson boneList()
   {
      OrderedJson bones = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         bones.push_back(_bones[_in.index(_bones.size(), "constrained bone")]);
      }
      return bones;
   }

   void readIk()
   {
      constexpr uint8_t isSkinRequired = 1, isBendPositive = 2, isCompressing = 4, isStretching = 8, isUniform = 16;
      constexpr uint8_t hasMix = 32, hasMixValue = 64, hasSoftness = 128;
      OrderedJson constraints = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson ik = OrderedJson::object();
         ik["name"] = name();
         ik["order"] = _in.varint();
         OrderedJson bones = boneList();
         const std::string target = _bones[_in.index(_bones.size(), "IK target")];
         const uint8_t flags = _in.byte();
         if ((flags & isSkinRequired) != 0)
         {
            ik["skin"] = true;
         }
         ik["bones"] = bones;
         ik["target"] = target;
         const float mix = ((flags & hasMix) == 0) ? 0.0f : (((flags & hasMixValue) != 0) ? _in.number() : 1.0f);
         putNumber(ik, "mix", mix, 1);
         if ((flags & hasSoftness) != 0)
         {
            putNumber(ik, "softness", _in.number(), 0);
         }
         if ((flags & isBendPositive) == 0)
         {
            ik["bendPositive"] = false;
         }
         if ((flags & isCompressing) != 0)
         {
            ik["compress"] = true;
         }
         if ((flags & isStretching) != 0)
         {
            ik["stretch"] = true;
         }
         if ((flags & isUniform) != 0)
         {
            ik["uniform"] = true;
         }
         _ik.push_back(ik["name"].get<std::string>());
         constraints.push_back(std::move(ik));
      }
      if (!constraints.empty())
      {
         _root["ik"] = constraints;
      }
   }

   // Floats that a flag byte says are present, in the order of the flag bits.
   void readFlaggedNumbers(OrderedJson& object, uint8_t flags, const std::vector<std::pair<uint8_t, const char*>>& fields)
   {
      for (const auto& [bit, key] : fields)
      {
         if ((flags & bit) != 0)
         {
            object[key] = cleanNumber(_in.number());
         }
      }
   }

   void readTransforms()
   {
      OrderedJson constraints = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson transform = OrderedJson::object();
         transform["name"] = name();
         transform["order"] = _in.varint();
         OrderedJson bones = boneList();
         const std::string target = _bones[_in.index(_bones.size(), "transform target")];
         const uint8_t flags = _in.byte();
         if ((flags & 1) != 0)
         {
            transform["skin"] = true;
         }
         transform["bones"] = bones;
         transform["target"] = target;
         if ((flags & 2) != 0)
         {
            transform["local"] = true;
         }
         if ((flags & 4) != 0)
         {
            transform["relative"] = true;
         }
         readFlaggedNumbers(transform, flags, {{8, "rotation"}, {16, "x"}, {32, "y"}, {64, "scaleX"}, {128, "scaleY"}});
         const uint8_t more = _in.byte();
         readFlaggedNumbers(transform, more, {{1, "shearY"}});
         // A mix the file leaves out is 0 in binary but 1 in JSON.
         std::vector<float> mixes;
         const std::vector<ValueField>& fields = transformMixFields();
         for (size_t f = 0; f < fields.size(); ++f)
         {
            const uint8_t bit = static_cast<uint8_t>(2u << f);
            mixes.push_back(((more & bit) != 0) ? _in.number() : 0.0f);
            const double fallback =
               (fields[f].fallbackField >= 0) ? mixes[static_cast<size_t>(fields[f].fallbackField)] : fields[f].fallback;
            putNumber(transform, fields[f].name, mixes.back(), fallback);
         }
         _transforms.push_back(transform["name"].get<std::string>());
         constraints.push_back(std::move(transform));
      }
      if (!constraints.empty())
      {
         _root["transform"] = constraints;
      }
   }

   void readPaths()
   {
      constexpr uint8_t hasRotation = 128;
      OrderedJson constraints = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson path = OrderedJson::object();
         path["name"] = name();
         path["order"] = _in.varint();
         if (_in.flag())
         {
            path["skin"] = true;
         }
         path["bones"] = boneList();
         path["target"] = _slots[_in.index(_slots.size(), "path target slot")];
         const uint8_t flags = _in.byte();
         const uint32_t positionMode = flags & 1;
         const uint32_t spacingMode = (flags >> 1) & 3;
         const uint32_t rotateMode = (flags >> 3) & 3;
         if (positionMode != 1)
         {
            path["positionMode"] = enumName(positionModeNames, positionMode, "path position mode");
         }
         if (spacingMode != 0)
         {
            path["spacingMode"] = enumName(spacingModeNames, spacingMode, "path spacing mode");
         }
         if (rotateMode != 0)
         {
            path["rotateMode"] = enumName(rotateModeNames, rotateMode, "path rotate mode");
         }
         if ((flags & hasRotation) != 0)
         {
            putNumber(path, "rotation", _in.number(), 0);
         }
         putNumber(path, "position", _in.number(), 0);
         putNumber(path, "spacing", _in.number(), 0);
         putNumber(path, "mixRotate", _in.number(), 1);
         putNumber(path, "mixX", _in.number(), 1);
         putNumber(path, "mixY", _in.number(), 1);
         _paths.push_back(path["name"].get<std::string>());
         constraints.push_back(std::move(path));
      }
      if (!constraints.empty())
      {
         _root["path"] = constraints;
      }
   }

   void readPhysics()
   {
      constexpr uint8_t hasLimit = 64, hasMass = 128, hasMix = 128;
      OrderedJson constraints = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson physics = OrderedJson::object();
         physics["name"] = name();
         physics["order"] = _in.varint();
         physics["bone"] = _bones[_in.index(_bones.size(), "physics bone")];
         const uint8_t flags = _in.byte();
         if ((flags & 1) != 0)
         {
            physics["skin"] = true;
         }
         readFlaggedNumbers(physics, flags, {{2, "x"}, {4, "y"}, {8, "rotate"}, {16, "scaleX"}, {32, "shearX"}});
         if ((flags & hasLimit) != 0)
         {
            putNumber(physics, "limit", _in.number(), defaultPhysicsLimit);
         }
         const int fps = _in.byte();
         if (fps != defaultPhysicsFps)
         {
            physics["fps"] = fps;
         }
         putNumber(physics, "inertia", _in.number(), 1);
         putNumber(physics, "strength", _in.number(), defaultPhysicsStrength);
         putNumber(physics, "damping", _in.number(), 1);
         if ((flags & hasMass) != 0)
         {
            const float massInverse = _in.number();
            putNumber(physics, "mass", (massInverse != 0) ? (1.0f / massInverse) : 0.0f, 1);
         }
         putNumber(physics, "wind", _in.number(), 0);
         putNumber(physics, "gravity", _in.number(), 0);
         const uint8_t globals = _in.byte();
         const std::array<const char*, 7> globalNames{
            "inertiaGlobal", "strengthGlobal", "dampingGlobal", "massGlobal", "windGlobal", "gravityGlobal", "mixGlobal"
         };
         for (size_t g = 0; g < globalNames.size(); ++g)
         {
            if ((globals & (1u << g)) != 0)
            {
               physics[globalNames[g]] = true;
            }
         }
         if ((globals & hasMix) != 0)
         {
            putNumber(physics, "mix", _in.number(), 1);
         }
         _physics.push_back(physics["name"].get<std::string>());
         constraints.push_back(std::move(physics));
      }
      if (!constraints.empty())
      {
         _root["physics"] = constraints;
      }
   }

   OrderedJson nameList(const std::vector<std::string>& names, const char* what)
   {
      OrderedJson list = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         list.push_back(names[_in.index(names.size(), what)]);
      }
      return list;
   }

   void readSkins()
   {
      OrderedJson skins = OrderedJson::array();
      if (auto skin = readSkin(true))
      {
         skins.push_back(std::move(*skin));
      }
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         skins.push_back(*readSkin(false));
      }
      nameLinkedMeshSkins(skins);
      if (!skins.empty())
      {
         _root["skins"] = skins;
      }
   }

   std::optional<OrderedJson> readSkin(bool isDefault)
   {
      OrderedJson skin = OrderedJson::object();
      size_t slotCount = 0;
      if (isDefault)
      {
         slotCount = _in.count();
         if (slotCount == 0)
         {
            return std::nullopt;
         }
         skin["name"] = defaultSkinName;
      }
      else
      {
         skin["name"] = name();
         if (_hasNonessential)
         {
            const uint32_t color = _in.int32();
            if (color != defaultSkinColor)
            {
               skin["color"] = hexColor(color, 4);
            }
         }
         const std::array<std::pair<const char*, const std::vector<std::string>*>, 5> lists{
            {{"bones", &_bones}, {"ik", &_ik}, {"transform", &_transforms}, {"path", &_paths}, {"physics", &_physics}}
         };
         for (const auto& [key, names] : lists)
         {
            OrderedJson list = nameList(*names, "skin bone or constraint");
            if (!list.empty())
            {
               skin[key] = list;
            }
         }
         slotCount = _in.count();
      }
      _skins.push_back(skin["name"].get<std::string>());
      OrderedJson attachments = OrderedJson::object();
      for (size_t i = 0; i < slotCount; ++i)
      {
         const std::string& slot = _slots[_in.index(_slots.size(), "skin slot")];
         const size_t count = _in.count();
         for (size_t a = 0; a < count; ++a)
         {
            const std::optional<std::string> key = _in.textRef();
            if (!key)
            {
               throw FormatError("an attachment without a name");
            }
            attachments[slot][*key] = readAttachment(*key);
         }
      }
      if (!attachments.empty())
      {
         skin["attachments"] = attachments;
      }
      return skin;
   }

   // Linked meshes point at a skin by its number, which may come later in the file.
   void nameLinkedMeshSkins(OrderedJson& skins) const
   {
      for (OrderedJson& skin : skins)
      {
         if (!skin.contains("attachments"))
         {
            continue;
         }
         for (auto& [slot, attachments] : skin["attachments"].items())
         {
            for (auto& [key, attachment] : attachments.items())
            {
               if (!attachment.contains("skin") || !attachment["skin"].is_number())
               {
                  continue;
               }
               const auto index = attachment["skin"].get<size_t>();
               if (index >= _skins.size())
               {
                  throw FormatError("a linked mesh of a skin that does not exist");
               }
               if (_skins[index] == defaultSkinName)
               {
                  attachment.erase("skin");
               }
               else
               {
                  attachment["skin"] = _skins[index];
               }
            }
         }
      }
   }

   void putColor(OrderedJson& object, uint32_t color, uint32_t fallback)
   {
      if (color != fallback)
      {
         object["color"] = hexColor(color, 4);
      }
   }

   void readNonessentialColor(OrderedJson& object, uint32_t fallback)
   {
      if (_hasNonessential)
      {
         putColor(object, _in.int32(), fallback);
      }
   }

   OrderedJson readSequence()
   {
      OrderedJson sequence = OrderedJson::object();
      sequence["count"] = _in.varint();
      const uint32_t start = _in.varint();
      const uint32_t digits = _in.varint();
      const uint32_t setup = _in.varint();
      if (start != 1)
      {
         sequence["start"] = start;
      }
      if (digits != 0)
      {
         sequence["digits"] = digits;
      }
      if (setup != 0)
      {
         sequence["setup"] = setup;
      }
      return sequence;
   }

   // The vertices of a vertex attachment: x, y pairs, or for weighted ones per vertex the bone
   // count followed by bone, x, y, weight for each bone.
   OrderedJson readVertices(bool isWeighted, size_t& vertexCount)
   {
      vertexCount = _in.count();
      OrderedJson vertices = OrderedJson::array();
      if (!isWeighted)
      {
         for (size_t i = 0; i < (vertexCount * 2); ++i)
         {
            vertices.push_back(cleanNumber(_in.number()));
         }
         return vertices;
      }
      for (size_t v = 0; v < vertexCount; ++v)
      {
         const size_t boneCount = _in.count();
         vertices.push_back(boneCount);
         for (size_t b = 0; b < boneCount; ++b)
         {
            vertices.push_back(_in.index(_bones.size(), "weight bone"));
            vertices.push_back(cleanNumber(_in.number()));
            vertices.push_back(cleanNumber(_in.number()));
            vertices.push_back(cleanNumber(_in.number()));
         }
      }
      return vertices;
   }

   OrderedJson readFloats(size_t count)
   {
      OrderedJson values = OrderedJson::array();
      for (size_t i = 0; i < count; ++i)
      {
         values.push_back(cleanNumber(_in.number()));
      }
      return values;
   }

   OrderedJson readIndices(size_t count)
   {
      OrderedJson values = OrderedJson::array();
      for (size_t i = 0; i < count; ++i)
      {
         values.push_back(_in.varint());
      }
      return values;
   }

   // Path, colour and sequence of regions and meshes, each present when its flag says so.
   void readImageReference(OrderedJson& attachment, uint8_t flags)
   {
      constexpr uint8_t hasPath = 16, hasColor = 32, hasSequence = 64;
      if ((flags & hasPath) != 0)
      {
         if (const auto path = _in.textRef())
         {
            attachment["path"] = *path;
         }
      }
      if ((flags & hasColor) != 0)
      {
         attachment["color"] = hexColor(_in.int32(), 4);
      }
      if ((flags & hasSequence) != 0)
      {
         attachment["sequence"] = readSequence();
      }
   }

   void readWidthAndHeight(OrderedJson& attachment)
   {
      if (_hasNonessential)
      {
         putNumber(attachment, "width", _in.number(), 0);
         putNumber(attachment, "height", _in.number(), 0);
      }
   }

   OrderedJson readAttachment(const std::string& key)
   {
      constexpr uint8_t bit4 = 16, bit5 = 32, bit6 = 64, bit7 = 128;
      const uint8_t flags = _in.byte();
      OrderedJson attachment = OrderedJson::object();
      if ((flags & attachmentHasName) != 0)
      {
         const std::optional<std::string> name = _in.textRef();
         if (name && (*name != key))
         {
            attachment["name"] = *name;
         }
      }
      const uint8_t type = flags & attachmentTypeMask;
      enumName(attachmentTypeNames, type, "attachment type");
      if (type != Region)
      {
         attachment["type"] = attachmentTypeNames[type];
      }
      size_t vertexCount = 0;
      switch (type)
      {
         case Region:
         {
            readImageReference(attachment, flags);
            const float rotation = ((flags & bit7) != 0) ? _in.number() : 0.0f;
            putNumber(attachment, "x", _in.number(), 0);
            putNumber(attachment, "y", _in.number(), 0);
            putNumber(attachment, "scaleX", _in.number(), 1);
            putNumber(attachment, "scaleY", _in.number(), 1);
            putNumber(attachment, "rotation", rotation, 0);
            attachment["width"] = cleanNumber(_in.number());
            attachment["height"] = cleanNumber(_in.number());
            break;
         }
         case BoundingBox:
         {
            OrderedJson vertices = readVertices((flags & bit4) != 0, vertexCount);
            attachment["vertexCount"] = vertexCount;
            attachment["vertices"] = vertices;
            readNonessentialColor(attachment, defaultBoundingBoxColor);
            break;
         }
         case Mesh:
         {
            readImageReference(attachment, flags);
            const uint32_t hull = _in.varint();
            OrderedJson vertices = readVertices((flags & bit7) != 0, vertexCount);
            attachment["uvs"] = readFloats(vertexCount * 2);
            const auto triangleCorners = static_cast<int64_t>((vertexCount * 2) - hull - 2) * 3;
            if (triangleCorners < 0)
            {
               throw FormatError("a mesh with more hull points than points");
            }
            attachment["triangles"] = readIndices(static_cast<size_t>(triangleCorners));
            attachment["vertices"] = vertices;
            attachment["hull"] = hull;
            if (_hasNonessential)
            {
               OrderedJson edges = readIndices(_in.count());
               if (!edges.empty())
               {
                  attachment["edges"] = edges;
               }
            }
            readWidthAndHeight(attachment);
            break;
         }
         case LinkedMesh:
         {
            readImageReference(attachment, flags);
            attachment["skin"] = _in.varint();  // named once every skin is read
            attachment["parent"] = _in.textRef().value_or("");
            if ((flags & bit7) == 0)
            {
               attachment["timelines"] = false;
            }
            readWidthAndHeight(attachment);
            break;
         }
         case Path:
         {
            if ((flags & bit4) != 0)
            {
               attachment["closed"] = true;
            }
            if ((flags & bit5) == 0)
            {
               attachment["constantSpeed"] = false;
            }
            OrderedJson vertices = readVertices((flags & bit6) != 0, vertexCount);
            attachment["vertexCount"] = vertexCount;
            attachment["vertices"] = vertices;
            attachment["lengths"] = readFloats(vertexCount / 3);
            readNonessentialColor(attachment, defaultPathColor);
            break;
         }
         case Point:
         {
            const float rotation = _in.number();
            putNumber(attachment, "x", _in.number(), 0);
            putNumber(attachment, "y", _in.number(), 0);
            putNumber(attachment, "rotation", rotation, 0);
            readNonessentialColor(attachment, defaultPointColor);
            break;
         }
         case Clipping:
         {
            attachment["end"] = _slots[_in.index(_slots.size(), "clipping end slot")];
            OrderedJson vertices = readVertices((flags & bit4) != 0, vertexCount);
            attachment["vertexCount"] = vertexCount;
            attachment["vertices"] = vertices;
            readNonessentialColor(attachment, defaultClippingColor);
            break;
         }
         default:
            break;
      }
      return attachment;
   }

   void readEvents()
   {
      OrderedJson events = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string eventName = name();
         EventData data;
         data.intValue = _in.signedVarint();
         data.floatValue = _in.number();
         data.stringValue = _in.text().value_or("");
         const std::optional<std::string> audio = _in.text();
         OrderedJson event = OrderedJson::object();
         if (data.intValue != 0)
         {
            event["int"] = data.intValue;
         }
         putNumber(event, "float", data.floatValue, 0);
         if (!data.stringValue.empty())
         {
            event["string"] = data.stringValue;
         }
         if (audio)
         {
            data.hasAudio = true;
            data.volume = _in.number();
            data.balance = _in.number();
            event["audio"] = *audio;
            putNumber(event, "volume", data.volume, 1);
            putNumber(event, "balance", data.balance, 0);
         }
         events[eventName] = event;
         _events.push_back(eventName);
         _eventData.push_back(data);
      }
      if (!events.empty())
      {
         _root["events"] = events;
      }
   }

   void readAnimations()
   {
      OrderedJson animations = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string animationName = name();
         animations[animationName] = readAnimation();
      }
      _root["animations"] = animations;
   }

   size_t frameCount()
   {
      const size_t count = _in.count();
      if (count == 0)
      {
         throw FormatError("a timeline without keys");
      }
      return count;
   }

   void readCurve(OrderedJson& key, size_t channels)
   {
      const uint8_t type = _in.byte();
      if (type == Stepped)
      {
         key["curve"] = "stepped";
      }
      else if (type == Bezier)
      {
         key["curve"] = readFloats(channels * handlesPerCurve);
      }
   }

   // The keys of a timeline that eases between values: the first key, then each next key's
   // values followed by the curve that leads to it, which JSON keeps on the earlier key.
   template <typename ReadValues>
   OrderedJson readCurveKeys(size_t channels, ReadValues&& readValues)
   {
      const size_t frames = frameCount();
      _in.varint();  // the number of bezier curves, which JSON does not keep
      OrderedJson keys = OrderedJson::array();
      OrderedJson key = keyAt(_in.number());
      readValues(key);
      for (size_t frame = 1; frame < frames; ++frame)
      {
         OrderedJson next = keyAt(_in.number());
         readValues(next);
         readCurve(key, channels);
         keys.push_back(std::move(key));
         key = std::move(next);
      }
      keys.push_back(std::move(key));
      return keys;
   }

   OrderedJson readValueKeys(const std::vector<ValueField>& fields)
   {
      return readCurveKeys(
         fields.size(),
         [this, &fields](OrderedJson& key)
         {
            std::vector<float> values;
            for (const ValueField& field : fields)
            {
               values.push_back(_in.number());
               const double fallback = (field.fallbackField >= 0) ? values[static_cast<size_t>(field.fallbackField)] : field.fallback;
               putNumber(key, field.name, values.back(), fallback);
            }
         }
      );
   }

   OrderedJson readSlotTimelines()
   {
      OrderedJson slots = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& slot = _slots[_in.index(_slots.size(), "animated slot")];
         const size_t timelines = _in.count();
         for (size_t t = 0; t < timelines; ++t)
         {
            const uint8_t type = _in.byte();
            if (type == slotAttachmentTimeline)
            {
               OrderedJson keys = OrderedJson::array();
               const size_t frames = frameCount();
               for (size_t f = 0; f < frames; ++f)
               {
                  OrderedJson key = keyAt(_in.number());
                  const std::optional<std::string> attachment = _in.textRef();
                  key["name"] = attachment ? OrderedJson(*attachment) : OrderedJson(nullptr);
                  keys.push_back(std::move(key));
               }
               slots[slot]["attachment"] = keys;
            }
            else if (type == slotAlphaTimeline)
            {
               slots[slot]["alpha"] = readCurveKeys(
                  1, [this](OrderedJson& key) { key["value"] = cleanNumber(static_cast<float>(_in.byte() / colorByteScale)); }
               );
            }
            else if (const ColorTimeline* timeline = findByType(colorTimelines(), type))
            {
               slots[slot][timeline->name] = readCurveKeys(
                  componentCount(*timeline),
                  [this, timeline](OrderedJson& key)
                  {
                     for (const ColorPart& part : timeline->parts)
                     {
                        uint32_t color = 0;
                        for (int c = 0; c < part.components; ++c)
                        {
                           color = (color << 8) | _in.byte();
                        }
                        key[part.name] = hexColor(color, part.components);
                     }
                  }
               );
            }
            else
            {
               throw FormatError("an unknown slot timeline");
            }
         }
      }
      return slots;
   }

   OrderedJson readBoneTimelines()
   {
      OrderedJson bones = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& bone = _bones[_in.index(_bones.size(), "animated bone")];
         const size_t timelines = _in.count();
         for (size_t t = 0; t < timelines; ++t)
         {
            const uint8_t type = _in.byte();
            if (type == boneInheritTimeline)
            {
               OrderedJson keys = OrderedJson::array();
               const size_t frames = frameCount();
               for (size_t f = 0; f < frames; ++f)
               {
                  OrderedJson key = keyAt(_in.number());
                  const uint8_t inherit = _in.byte();
                  if (inherit != 0)
                  {
                     key["inherit"] = enumName(inheritNames, inherit, "bone inherit mode");
                  }
                  keys.push_back(std::move(key));
               }
               bones[bone]["inherit"] = keys;
               continue;
            }
            const ValueTimeline* timeline = findByType(boneTimelines(), type);
            if (timeline == nullptr)
            {
               throw FormatError("an unknown bone timeline");
            }
            bones[bone][timeline->name] = readValueKeys(timeline->fields);
         }
      }
      return bones;
   }

   OrderedJson ikKey(uint8_t flags, float time, float mix, float softness)
   {
      constexpr uint8_t isBendPositive = 8, isCompressing = 16, isStretching = 32;
      // The bend is always stated: some readers, Kinetik among them, let a key without one keep
      // the setup pose's bend instead of Spine's default.
      OrderedJson key = keyAt(time);
      putNumber(key, "mix", mix, 1);
      putNumber(key, "softness", softness, 0);
      key["bendPositive"] = (flags & isBendPositive) != 0;
      if ((flags & isCompressing) != 0)
      {
         key["compress"] = true;
      }
      if ((flags & isStretching) != 0)
      {
         key["stretch"] = true;
      }
      return key;
   }

   // IK keys carry their flags first; the flags of a key also say how the curve before it eases.
   OrderedJson readIkKeys()
   {
      constexpr uint8_t hasMix = 1, hasMixValue = 2, hasSoftness = 4, isStepped = 64, isBezier = 128;
      constexpr size_t ikChannels = 2;  // mix and softness
      const size_t frames = frameCount();
      _in.varint();  // the number of bezier curves
      auto readKey = [this]() -> std::pair<uint8_t, OrderedJson>
      {
         const uint8_t flags = _in.byte();
         const float time = _in.number();
         const float mix = ((flags & hasMix) == 0) ? 0.0f : (((flags & hasMixValue) != 0) ? _in.number() : 1.0f);
         const float softness = ((flags & hasSoftness) != 0) ? _in.number() : 0.0f;
         return {flags, ikKey(flags, time, mix, softness)};
      };
      OrderedJson keys = OrderedJson::array();
      OrderedJson key = readKey().second;
      for (size_t frame = 1; frame < frames; ++frame)
      {
         auto [flags, next] = readKey();
         if ((flags & isStepped) != 0)
         {
            key["curve"] = "stepped";
         }
         else if ((flags & isBezier) != 0)
         {
            key["curve"] = readFloats(ikChannels * handlesPerCurve);
         }
         keys.push_back(std::move(key));
         key = std::move(next);
      }
      keys.push_back(std::move(key));
      return keys;
   }

   OrderedJson readIkTimelines()
   {
      OrderedJson timelines = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& ik = _ik[_in.index(_ik.size(), "animated IK constraint")];
         timelines[ik] = readIkKeys();
      }
      return timelines;
   }

   OrderedJson readTransformTimelines()
   {
      OrderedJson timelines = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& transform = _transforms[_in.index(_transforms.size(), "animated transform constraint")];
         timelines[transform] = readValueKeys(transformMixFields());
      }
      return timelines;
   }

   OrderedJson readPathTimelines()
   {
      OrderedJson constraints = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& path = _paths[_in.index(_paths.size(), "animated path constraint")];
         const size_t timelines = _in.count();
         for (size_t t = 0; t < timelines; ++t)
         {
            const ValueTimeline* timeline = findByType(pathTimelines(), _in.byte());
            if (timeline == nullptr)
            {
               throw FormatError("an unknown path timeline");
            }
            constraints[path][timeline->name] = readValueKeys(timeline->fields);
         }
      }
      return constraints;
   }

   OrderedJson readPhysicsTimelines()
   {
      OrderedJson constraints = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         // 0 stands for all physics constraints, which JSON names "".
         const size_t index = _in.index(_physics.size() + 1, "animated physics constraint");
         const std::string physics = (index == 0) ? std::string() : _physics[index - 1];
         const size_t timelines = _in.count();
         for (size_t t = 0; t < timelines; ++t)
         {
            const uint8_t type = _in.byte();
            if (type == physicsResetTimeline)
            {
               OrderedJson keys = OrderedJson::array();
               const size_t frames = frameCount();
               for (size_t f = 0; f < frames; ++f)
               {
                  keys.push_back(keyAt(_in.number()));
               }
               constraints[physics]["reset"] = keys;
               continue;
            }
            const ValueTimeline* timeline = findByType(physicsTimelines(), type);
            if (timeline == nullptr)
            {
               throw FormatError("an unknown physics timeline");
            }
            constraints[physics][timeline->name] = readValueKeys(timeline->fields);
         }
      }
      return constraints;
   }

   OrderedJson readSequenceKeys()
   {
      OrderedJson keys = OrderedJson::array();
      const size_t frames = frameCount();
      float lastDelay = 0;
      for (size_t f = 0; f < frames; ++f)
      {
         OrderedJson key = keyAt(_in.number());
         const uint32_t modeAndIndex = _in.int32();
         const float delay = _in.number();
         const uint32_t mode = modeAndIndex & sequenceModeMask;
         if (mode != 0)
         {
            key["mode"] = enumName(sequenceModeNames, mode, "sequence mode");
         }
         const auto index = static_cast<int32_t>(modeAndIndex) >> sequenceModeBits;
         if (index != 0)
         {
            key["index"] = index;
         }
         putNumber(key, "delay", delay, lastDelay);
         lastDelay = delay;
         keys.push_back(std::move(key));
      }
      return keys;
   }

   OrderedJson readAttachmentTimelines()
   {
      OrderedJson skins = OrderedJson::object();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         const std::string& skin = _skins[_in.index(_skins.size(), "animated skin")];
         const size_t slots = _in.count();
         for (size_t s = 0; s < slots; ++s)
         {
            const std::string& slot = _slots[_in.index(_slots.size(), "animated slot")];
            const size_t timelines = _in.count();
            for (size_t t = 0; t < timelines; ++t)
            {
               const std::string attachment = _in.textRef().value_or("");
               const uint8_t type = _in.byte();
               if (type == deformTimeline)
               {
                  skins[skin][slot][attachment]["deform"] = readCurveKeys(
                     1,
                     [this](OrderedJson& key)
                     {
                        const size_t count = _in.count();
                        if (count == 0)
                        {
                           return;
                        }
                        const uint32_t offset = _in.varint();
                        if (offset != 0)
                        {
                           key["offset"] = offset;
                        }
                        key["vertices"] = readFloats(count);
                     }
                  );
               }
               else if (type == sequenceTimeline)
               {
                  skins[skin][slot][attachment]["sequence"] = readSequenceKeys();
               }
               else
               {
                  throw FormatError("an unknown attachment timeline");
               }
            }
         }
      }
      return skins;
   }

   OrderedJson readDrawOrder()
   {
      OrderedJson keys = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson key = keyAt(_in.number());
         const size_t offsetCount = _in.count();
         if (offsetCount > 0)
         {
            OrderedJson offsets = OrderedJson::array();
            for (size_t o = 0; o < offsetCount; ++o)
            {
               const std::string& slot = _slots[_in.index(_slots.size(), "reordered slot")];
               offsets.push_back({{"slot", slot}, {"offset", static_cast<int32_t>(_in.varint())}});
            }
            key["offsets"] = offsets;
         }
         keys.push_back(std::move(key));
      }
      return keys;
   }

   OrderedJson readEventKeys()
   {
      OrderedJson keys = OrderedJson::array();
      const size_t count = _in.count();
      for (size_t i = 0; i < count; ++i)
      {
         OrderedJson key = keyAt(_in.number());
         const size_t index = _in.index(_events.size(), "event");
         const EventData& data = _eventData[index];
         key["name"] = _events[index];
         const int32_t intValue = _in.signedVarint();
         if (intValue != data.intValue)
         {
            key["int"] = intValue;
         }
         putNumber(key, "float", _in.number(), data.floatValue);
         if (const auto text = _in.text(); text && (*text != data.stringValue))
         {
            key["string"] = *text;
         }
         if (data.hasAudio)
         {
            putNumber(key, "volume", _in.number(), data.volume);
            putNumber(key, "balance", _in.number(), data.balance);
         }
         keys.push_back(std::move(key));
      }
      return keys;
   }

   OrderedJson readAnimation()
   {
      _in.varint();  // the number of timelines, which JSON does not keep
      OrderedJson animation = OrderedJson::object();
      auto put = [&animation](const char* key, OrderedJson value)
      {
         if (!value.empty())
         {
            animation[key] = std::move(value);
         }
      };
      put("slots", readSlotTimelines());
      put("bones", readBoneTimelines());
      put("ik", readIkTimelines());
      put("transform", readTransformTimelines());
      put("path", readPathTimelines());
      put("physics", readPhysicsTimelines());
      put("attachments", readAttachmentTimelines());
      put("drawOrder", readDrawOrder());
      put("events", readEventKeys());
      return animation;
   }

   BinaryInput _in;
   OrderedJson _root = OrderedJson::object();
   bool _hasNonessential = false;
   std::vector<std::string> _bones;
   std::vector<std::string> _slots;
   std::vector<std::string> _ik;
   std::vector<std::string> _transforms;
   std::vector<std::string> _paths;
   std::vector<std::string> _physics;
   std::vector<std::string> _skins;
   std::vector<std::string> _events;
   std::vector<EventData> _eventData;
};

// JSON members with the values Spine assumes when they are missing.
double numberOr(const OrderedJson& object, const char* key, double fallback)
{
   const auto it = object.find(key);
   return ((it != object.end()) && it->is_number()) ? it->get<double>() : fallback;
}

bool flagOr(const OrderedJson& object, const char* key, bool fallback)
{
   const auto it = object.find(key);
   return ((it != object.end()) && it->is_boolean()) ? it->get<bool>() : fallback;
}

std::optional<std::string> textOf(const OrderedJson& object, const char* key)
{
   const auto it = object.find(key);
   return ((it != object.end()) && it->is_string()) ? std::optional<std::string>(it->get<std::string>()) : std::nullopt;
}

std::string requiredText(const OrderedJson& object, const char* key, const char* what)
{
   const std::optional<std::string> text = textOf(object, key);
   if (!text)
   {
      throw FormatError(std::string("a ") + what + " without a " + key);
   }
   return *text;
}

const OrderedJson& listOf(const OrderedJson& object, const char* key)
{
   static const OrderedJson empty = OrderedJson::array();
   const auto it = object.find(key);
   return ((it != object.end()) && it->is_array()) ? *it : empty;
}

const OrderedJson& membersOf(const OrderedJson& object, const char* key)
{
   static const OrderedJson empty = OrderedJson::object();
   const auto it = object.find(key);
   return ((it != object.end()) && it->is_object()) ? *it : empty;
}

uint32_t colorOr(const OrderedJson& object, const char* key, uint32_t fallback)
{
   const std::optional<std::string> text = textOf(object, key);
   return text ? parseColor(*text, 4) : fallback;
}

// Numbers of named things: bones, slots, constraints, skins and events.
class NameIndex
{
public:
   void add(const std::string& name)
   {
      _indices.emplace(name, _count);
      ++_count;
   }

   uint32_t at(const std::string& name, const char* what) const
   {
      const auto it = _indices.find(name);
      if (it == _indices.end())
      {
         throw FormatError(std::string("no ") + what + " named " + name);
      }
      return it->second;
   }

   size_t size() const
   {
      return _count;
   }

private:
   std::map<std::string, uint32_t> _indices;  // the first of equal names, as Spine finds them
   uint32_t _count = 0;
};

// Names used by attachments and keys are written once, in a table at the start of the file.
class StringTable
{
public:
   uint32_t reference(const std::optional<std::string>& text)
   {
      if (!text)
      {
         return 0;
      }
      const auto [it, isNew] = _indices.emplace(*text, static_cast<uint32_t>(_strings.size() + 1));
      if (isNew)
      {
         _strings.push_back(*text);
      }
      return it->second;
   }

   const std::vector<std::string>& strings() const
   {
      return _strings;
   }

private:
   std::vector<std::string> _strings;
   std::map<std::string, uint32_t> _indices;
};

// The timelines of a JSON group that have keys; Spine skips the empty ones.
std::vector<std::pair<std::string, const OrderedJson*>> keyedTimelines(const OrderedJson& group)
{
   std::vector<std::pair<std::string, const OrderedJson*>> timelines;
   for (const auto& [name, keys] : group.items())
   {
      if (keys.is_array() && !keys.empty())
      {
         timelines.emplace_back(name, &keys);
      }
   }
   return timelines;
}

// Turns a Spine 4 JSON document into a binary skeleton.
class JsonToBinary
{
public:
   explicit JsonToBinary(const OrderedJson& root) : _root(root)
   {
   }

   std::vector<uint8_t> write()
   {
      checkVersion();
      indexNames();
      BinaryOutput body;
      writeBones(body);
      writeSlots(body);
      writeIk(body);
      writeTransforms(body);
      writePaths(body);
      writePhysics(body);
      writeSkins(body);
      writeEvents(body);
      writeAnimations(body);

      BinaryOutput file;
      writeHeader(file);
      file.varint(static_cast<uint32_t>(_strings.strings().size()));
      for (const std::string& text : _strings.strings())
      {
         file.text(text);
      }
      file.append(body);
      return file.bytes();
   }

private:
   struct EventData
   {
      int32_t intValue = 0;
      double floatValue = 0;
      bool hasAudio = false;
      double volume = 1;
      double balance = 0;
   };

   const OrderedJson& skeleton() const
   {
      return membersOf(_root, "skeleton");
   }

   void checkVersion() const
   {
      const std::string version = textOf(skeleton(), "spine").value_or("");
      const bool hasSpine3Skins = !membersOf(_root, "skins").empty();
      if (version.starts_with("3.") || hasSpine3Skins)
      {
         throw FormatError("it is a Spine 3 skeleton, which only JSON keeps; save it from Spine 4 first");
      }
   }

   void indexNames()
   {
      for (const OrderedJson& bone : listOf(_root, "bones"))
      {
         _bones.add(requiredText(bone, "name", "bone"));
      }
      for (const OrderedJson& slot : listOf(_root, "slots"))
      {
         _slots.add(requiredText(slot, "name", "slot"));
      }
      const std::array<std::pair<const char*, NameIndex*>, 4> constraints{
         {{"ik", &_ik}, {"transform", &_transforms}, {"path", &_paths}, {"physics", &_physics}}
      };
      for (const auto& [key, index] : constraints)
      {
         for (const OrderedJson& constraint : listOf(_root, key))
         {
            index->add(requiredText(constraint, "name", "constraint"));
         }
      }
      // The default skin comes first, and only when it holds attachments.
      if (defaultSkin() != nullptr)
      {
         _skins.add(defaultSkinName);
      }
      for (const OrderedJson& skin : listOf(_root, "skins"))
      {
         const std::string name = requiredText(skin, "name", "skin");
         if (name != defaultSkinName)
         {
            _skins.add(name);
         }
      }
      for (const auto& [name, event] : membersOf(_root, "events").items())
      {
         _events.add(name);
         EventData data;
         data.intValue = static_cast<int32_t>(numberOr(event, "int", 0));
         data.floatValue = numberOr(event, "float", 0);
         data.hasAudio = textOf(event, "audio").has_value();
         data.volume = numberOr(event, "volume", 1);
         data.balance = numberOr(event, "balance", 0);
         _eventData.push_back(data);
      }
   }

   const OrderedJson* defaultSkin() const
   {
      for (const OrderedJson& skin : listOf(_root, "skins"))
      {
         if ((textOf(skin, "name") == defaultSkinName) && !membersOf(skin, "attachments").empty())
         {
            return &skin;
         }
      }
      return nullptr;
   }

   void writeHeader(BinaryOutput& out) const
   {
      const OrderedJson& s = skeleton();
      const std::string hash = textOf(s, "hash").value_or("");
      uint64_t hashValue = 0;
      std::from_chars(hash.data(), hash.data() + hash.size(), hashValue);  // Spine's own hashes are not numbers: 0
      out.int64(hashValue);
      const std::string version = textOf(s, "spine").value_or("");
      out.text(version.starts_with(binaryVersionPrefix) ? version : std::string(writtenBinaryVersion));
      out.number(numberOr(s, "x", 0));
      out.number(numberOr(s, "y", 0));
      out.number(numberOr(s, "width", 0));
      out.number(numberOr(s, "height", 0));
      out.number(numberOr(s, "referenceScale", defaultReferenceScale));
      out.flag(true);  // the editor extras follow
      out.number(numberOr(s, "fps", 30));
      out.text(textOf(s, "images"));
      out.text(textOf(s, "audio"));
   }

   void writeBones(BinaryOutput& out) const
   {
      const OrderedJson& bones = listOf(_root, "bones");
      out.varint(static_cast<uint32_t>(bones.size()));
      for (size_t i = 0; i < bones.size(); ++i)
      {
         const OrderedJson& bone = bones[i];
         out.text(requiredText(bone, "name", "bone"));
         if (i > 0)
         {
            const uint32_t parent = _bones.at(requiredText(bone, "parent", "bone other than the root"), "bone");
            if (parent >= i)
            {
               throw FormatError("the bone " + bone["name"].get<std::string>() + " comes before its parent");
            }
            out.varint(parent);
         }
         out.number(numberOr(bone, "rotation", 0));
         out.number(numberOr(bone, "x", 0));
         out.number(numberOr(bone, "y", 0));
         out.number(numberOr(bone, "scaleX", 1));
         out.number(numberOr(bone, "scaleY", 1));
         out.number(numberOr(bone, "shearX", 0));
         out.number(numberOr(bone, "shearY", 0));
         out.number(numberOr(bone, "length", 0));
         // Spine 4.2 calls it "inherit"; earlier versions "transform".
         const std::string inherit = textOf(bone, "inherit").value_or(textOf(bone, "transform").value_or("normal"));
         out.byte(enumIndex(inheritNames, inherit, "bone inherit mode"));
         out.flag(flagOr(bone, "skin", false));
         out.int32(colorOr(bone, "color", defaultBoneColor));
         out.text(textOf(bone, "icon"));
         out.flag(flagOr(bone, "visible", true));
      }
   }

   void writeSlots(BinaryOutput& out)
   {
      const OrderedJson& slots = listOf(_root, "slots");
      out.varint(static_cast<uint32_t>(slots.size()));
      for (const OrderedJson& slot : slots)
      {
         out.text(requiredText(slot, "name", "slot"));
         out.varint(_bones.at(requiredText(slot, "bone", "slot"), "bone"));
         out.int32(colorOr(slot, "color", white));
         const std::optional<std::string> dark = textOf(slot, "dark");
         out.int32(dark ? parseColor(*dark, 3) : noDarkColor);
         out.varint(_strings.reference(textOf(slot, "attachment")));
         out.varint(enumIndex(blendNames, textOf(slot, "blend").value_or("normal"), "blend mode"));
         out.flag(flagOr(slot, "visible", true));
      }
   }

   void writeBoneList(BinaryOutput& out, const OrderedJson& constraint) const
   {
      const OrderedJson& bones = listOf(constraint, "bones");
      out.varint(static_cast<uint32_t>(bones.size()));
      for (const OrderedJson& bone : bones)
      {
         out.varint(_bones.at(bone.get<std::string>(), "bone"));
      }
   }

   void writeIk(BinaryOutput& out) const
   {
      constexpr uint8_t isSkinRequired = 1, isBendPositive = 2, isCompressing = 4, isStretching = 8, isUniform = 16;
      constexpr uint8_t hasMix = 32, hasMixValue = 64, hasSoftness = 128;
      const OrderedJson& constraints = listOf(_root, "ik");
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const OrderedJson& ik : constraints)
      {
         out.text(requiredText(ik, "name", "IK constraint"));
         out.varint(static_cast<uint32_t>(numberOr(ik, "order", 0)));
         writeBoneList(out, ik);
         out.varint(_bones.at(requiredText(ik, "target", "IK constraint"), "bone"));
         const auto mix = static_cast<float>(numberOr(ik, "mix", 1));
         const auto softness = static_cast<float>(numberOr(ik, "softness", 0));
         uint8_t flags = 0;
         flags |= flagOr(ik, "skin", false) ? isSkinRequired : 0;
         flags |= flagOr(ik, "bendPositive", true) ? isBendPositive : 0;
         flags |= flagOr(ik, "compress", false) ? isCompressing : 0;
         flags |= flagOr(ik, "stretch", false) ? isStretching : 0;
         flags |= flagOr(ik, "uniform", false) ? isUniform : 0;
         flags |= (mix != 0) ? hasMix : 0;
         flags |= ((mix != 0) && (mix != 1)) ? hasMixValue : 0;
         flags |= (softness != 0) ? hasSoftness : 0;
         out.byte(flags);
         if ((flags & hasMixValue) != 0)
         {
            out.number(mix);
         }
         if ((flags & hasSoftness) != 0)
         {
            out.number(softness);
         }
      }
   }

   // A flag byte for numbers that are not 0, then those numbers in the order of their bits.
   static void writeFlaggedNumbers(BinaryOutput& out, uint8_t flags, const std::vector<std::pair<uint8_t, double>>& fields)
   {
      for (const auto& [bit, value] : fields)
      {
         flags |= (static_cast<float>(value) != 0) ? bit : 0;
      }
      out.byte(flags);
      for (const auto& [bit, value] : fields)
      {
         if (static_cast<float>(value) != 0)
         {
            out.number(value);
         }
      }
   }

   void writeTransforms(BinaryOutput& out) const
   {
      const OrderedJson& constraints = listOf(_root, "transform");
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const OrderedJson& transform : constraints)
      {
         out.text(requiredText(transform, "name", "transform constraint"));
         out.varint(static_cast<uint32_t>(numberOr(transform, "order", 0)));
         writeBoneList(out, transform);
         out.varint(_bones.at(requiredText(transform, "target", "transform constraint"), "bone"));
         uint8_t flags = 0;
         flags |= flagOr(transform, "skin", false) ? 1 : 0;
         flags |= flagOr(transform, "local", false) ? 2 : 0;
         flags |= flagOr(transform, "relative", false) ? 4 : 0;
         writeFlaggedNumbers(
            out,
            flags,
            {{8, numberOr(transform, "rotation", 0)},
             {16, numberOr(transform, "x", 0)},
             {32, numberOr(transform, "y", 0)},
             {64, numberOr(transform, "scaleX", 0)},
             {128, numberOr(transform, "scaleY", 0)}}
         );
         std::vector<std::pair<uint8_t, double>> more{{1, numberOr(transform, "shearY", 0)}};
         const std::vector<ValueField>& fields = transformMixFields();
         std::vector<double> mixes;
         for (size_t f = 0; f < fields.size(); ++f)
         {
            const double fallback =
               (fields[f].fallbackField >= 0) ? mixes[static_cast<size_t>(fields[f].fallbackField)] : fields[f].fallback;
            mixes.push_back(numberOr(transform, fields[f].name, fallback));
            more.emplace_back(static_cast<uint8_t>(2u << f), mixes.back());
         }
         writeFlaggedNumbers(out, 0, more);
      }
   }

   void writePaths(BinaryOutput& out) const
   {
      constexpr uint8_t hasRotation = 128;
      const OrderedJson& constraints = listOf(_root, "path");
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const OrderedJson& path : constraints)
      {
         out.text(requiredText(path, "name", "path constraint"));
         out.varint(static_cast<uint32_t>(numberOr(path, "order", 0)));
         out.flag(flagOr(path, "skin", false));
         writeBoneList(out, path);
         out.varint(_slots.at(requiredText(path, "target", "path constraint"), "slot"));
         const double rotation = numberOr(path, "rotation", 0);
         uint8_t flags = enumIndex(positionModeNames, textOf(path, "positionMode").value_or("percent"), "path position mode");
         flags |= enumIndex(spacingModeNames, textOf(path, "spacingMode").value_or("length"), "path spacing mode") << 1;
         flags |= enumIndex(rotateModeNames, textOf(path, "rotateMode").value_or("tangent"), "path rotate mode") << 3;
         flags |= (static_cast<float>(rotation) != 0) ? hasRotation : 0;
         out.byte(flags);
         if ((flags & hasRotation) != 0)
         {
            out.number(rotation);
         }
         out.number(numberOr(path, "position", 0));
         out.number(numberOr(path, "spacing", 0));
         out.number(numberOr(path, "mixRotate", 1));
         out.number(numberOr(path, "mixX", 1));
         out.number(numberOr(path, "mixY", 1));
      }
   }

   void writePhysics(BinaryOutput& out) const
   {
      constexpr uint8_t hasLimit = 64, hasMass = 128, hasMix = 128;
      const OrderedJson& constraints = listOf(_root, "physics");
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const OrderedJson& physics : constraints)
      {
         out.text(requiredText(physics, "name", "physics constraint"));
         out.varint(static_cast<uint32_t>(numberOr(physics, "order", 0)));
         out.varint(_bones.at(requiredText(physics, "bone", "physics constraint"), "bone"));
         const double limit = numberOr(physics, "limit", defaultPhysicsLimit);
         const double mass = numberOr(physics, "mass", 1);
         uint8_t flags = flagOr(physics, "skin", false) ? 1 : 0;
         flags |= (static_cast<float>(limit) != static_cast<float>(defaultPhysicsLimit)) ? hasLimit : 0;
         flags |= (static_cast<float>(mass) != 1) ? hasMass : 0;
         for (const auto& [bit, key] :
              std::array<std::pair<uint8_t, const char*>, 5>{{{2, "x"}, {4, "y"}, {8, "rotate"}, {16, "scaleX"}, {32, "shearX"}}})
         {
            flags |= (static_cast<float>(numberOr(physics, key, 0)) != 0) ? bit : 0;
         }
         out.byte(flags);
         for (const auto& [bit, key] :
              std::array<std::pair<uint8_t, const char*>, 5>{{{2, "x"}, {4, "y"}, {8, "rotate"}, {16, "scaleX"}, {32, "shearX"}}})
         {
            if ((flags & bit) != 0)
            {
               out.number(numberOr(physics, key, 0));
            }
         }
         if ((flags & hasLimit) != 0)
         {
            out.number(limit);
         }
         const double fps = std::clamp(numberOr(physics, "fps", defaultPhysicsFps), 1.0, static_cast<double>(maxPhysicsFps));
         out.byte(static_cast<uint8_t>(std::lround(fps)));
         out.number(numberOr(physics, "inertia", 1));
         out.number(numberOr(physics, "strength", defaultPhysicsStrength));
         out.number(numberOr(physics, "damping", 1));
         if ((flags & hasMass) != 0)
         {
            out.number((mass != 0) ? (1.0 / mass) : 0.0);
         }
         out.number(numberOr(physics, "wind", 0));
         out.number(numberOr(physics, "gravity", 0));
         const double mix = numberOr(physics, "mix", 1);
         const std::array<const char*, 7> globalNames{
            "inertiaGlobal", "strengthGlobal", "dampingGlobal", "massGlobal", "windGlobal", "gravityGlobal", "mixGlobal"
         };
         uint8_t globals = 0;
         for (size_t g = 0; g < globalNames.size(); ++g)
         {
            globals |= flagOr(physics, globalNames[g], false) ? static_cast<uint8_t>(1u << g) : 0;
         }
         globals |= (static_cast<float>(mix) != 1) ? hasMix : 0;
         out.byte(globals);
         if ((globals & hasMix) != 0)
         {
            out.number(mix);
         }
      }
   }

   void writeNameList(BinaryOutput& out, const OrderedJson& skin, const char* key, const NameIndex& names, const char* what) const
   {
      const OrderedJson& list = listOf(skin, key);
      out.varint(static_cast<uint32_t>(list.size()));
      for (const OrderedJson& name : list)
      {
         out.varint(names.at(name.get<std::string>(), what));
      }
   }

   void writeSkins(BinaryOutput& out)
   {
      if (const OrderedJson* skin = defaultSkin())
      {
         writeSkinAttachments(out, *skin);
      }
      else
      {
         out.varint(0);
      }
      std::vector<const OrderedJson*> others;
      for (const OrderedJson& skin : listOf(_root, "skins"))
      {
         if (textOf(skin, "name") != defaultSkinName)
         {
            others.push_back(&skin);
         }
      }
      out.varint(static_cast<uint32_t>(others.size()));
      for (const OrderedJson* skin : others)
      {
         out.text(requiredText(*skin, "name", "skin"));
         out.int32(colorOr(*skin, "color", defaultSkinColor));
         writeNameList(out, *skin, "bones", _bones, "bone");
         writeNameList(out, *skin, "ik", _ik, "IK constraint");
         writeNameList(out, *skin, "transform", _transforms, "transform constraint");
         writeNameList(out, *skin, "path", _paths, "path constraint");
         writeNameList(out, *skin, "physics", _physics, "physics constraint");
         writeSkinAttachments(out, *skin);
      }
   }

   void writeSkinAttachments(BinaryOutput& out, const OrderedJson& skin)
   {
      const OrderedJson& slots = membersOf(skin, "attachments");
      out.varint(static_cast<uint32_t>(slots.size()));
      for (const auto& [slot, attachments] : slots.items())
      {
         out.varint(_slots.at(slot, "slot"));
         out.varint(static_cast<uint32_t>(attachments.size()));
         for (const auto& [key, attachment] : attachments.items())
         {
            out.varint(_strings.reference(key));
            writeAttachment(out, key, attachment);
         }
      }
   }

   void writeVertices(BinaryOutput& out, const OrderedJson& vertices, size_t vertexCount, bool isWeighted, const std::string& name) const
   {
      out.varint(static_cast<uint32_t>(vertexCount));
      if (!isWeighted)
      {
         for (const OrderedJson& value : vertices)
         {
            out.number(value.get<double>());
         }
         return;
      }
      constexpr size_t valuesPerBone = 4;  // bone, x, y, weight
      size_t at = 0;
      for (size_t v = 0; v < vertexCount; ++v)
      {
         const auto boneCount = (at < vertices.size()) ? vertices[at++].get<size_t>() : 0;
         if ((at + (boneCount * valuesPerBone)) > vertices.size())
         {
            throw FormatError("the vertices of " + name + " are incomplete");
         }
         out.varint(static_cast<uint32_t>(boneCount));
         for (size_t b = 0; b < boneCount; ++b)
         {
            const auto bone = vertices[at].get<size_t>();
            if (bone >= _bones.size())
            {
               throw FormatError("the vertices of " + name + " name a bone that does not exist");
            }
            out.varint(static_cast<uint32_t>(bone));
            out.number(vertices[at + 1].get<double>());
            out.number(vertices[at + 2].get<double>());
            out.number(vertices[at + 3].get<double>());
            at += valuesPerBone;
         }
      }
   }

   static void writeSequence(BinaryOutput& out, const OrderedJson& sequence)
   {
      out.varint(static_cast<uint32_t>(numberOr(sequence, "count", 0)));
      out.varint(static_cast<uint32_t>(numberOr(sequence, "start", 1)));
      out.varint(static_cast<uint32_t>(numberOr(sequence, "digits", 0)));
      out.varint(static_cast<uint32_t>(numberOr(sequence, "setup", 0)));
   }

   // The flags of a region's or mesh's path, colour and sequence.
   static uint8_t imageReferenceFlags(const OrderedJson& attachment)
   {
      constexpr uint8_t hasPath = 16, hasColor = 32, hasSequence = 64;
      uint8_t flags = textOf(attachment, "path") ? hasPath : 0;
      flags |= (colorOr(attachment, "color", white) != white) ? hasColor : 0;
      flags |= attachment.contains("sequence") ? hasSequence : 0;
      return flags;
   }

   void writeImageReference(BinaryOutput& out, const OrderedJson& attachment, uint8_t flags)
   {
      constexpr uint8_t hasPath = 16, hasColor = 32, hasSequence = 64;
      if ((flags & hasPath) != 0)
      {
         out.varint(_strings.reference(textOf(attachment, "path")));
      }
      if ((flags & hasColor) != 0)
      {
         out.int32(colorOr(attachment, "color", white));
      }
      if ((flags & hasSequence) != 0)
      {
         writeSequence(out, attachment["sequence"]);
      }
   }

   void writeAttachment(BinaryOutput& out, const std::string& key, const OrderedJson& attachment)
   {
      constexpr uint8_t bit4 = 16, bit5 = 32, bit6 = 64, bit7 = 128;
      const uint8_t type = enumIndex(attachmentTypeNames, textOf(attachment, "type").value_or("region"), "attachment type");
      const std::optional<std::string> name = textOf(attachment, "name");
      const bool hasName = name && (*name != key);
      const auto writeFlags = [&](uint8_t flags)
      {
         out.byte(static_cast<uint8_t>(type | flags | (hasName ? attachmentHasName : 0)));
         if (hasName)
         {
            out.varint(_strings.reference(name));
         }
      };
      const OrderedJson& vertices = listOf(attachment, "vertices");
      const auto vertexCount = static_cast<size_t>(numberOr(attachment, "vertexCount", 0));
      const bool isWeighted = vertices.size() != (vertexCount * 2);
      switch (type)
      {
         case Region:
         {
            const double rotation = numberOr(attachment, "rotation", 0);
            const uint8_t flags = imageReferenceFlags(attachment) | ((static_cast<float>(rotation) != 0) ? bit7 : 0);
            writeFlags(flags);
            writeImageReference(out, attachment, flags);
            if ((flags & bit7) != 0)
            {
               out.number(rotation);
            }
            out.number(numberOr(attachment, "x", 0));
            out.number(numberOr(attachment, "y", 0));
            out.number(numberOr(attachment, "scaleX", 1));
            out.number(numberOr(attachment, "scaleY", 1));
            out.number(numberOr(attachment, "width", 0));
            out.number(numberOr(attachment, "height", 0));
            break;
         }
         case BoundingBox:
            writeFlags(isWeighted ? bit4 : 0);
            writeVertices(out, vertices, vertexCount, isWeighted, key);
            out.int32(colorOr(attachment, "color", defaultBoundingBoxColor));
            break;
         case Mesh:
            writeMesh(out, key, attachment, writeFlags);
            break;
         case LinkedMesh:
         {
            const uint8_t flags = imageReferenceFlags(attachment) | (flagOr(attachment, "timelines", true) ? bit7 : 0);
            writeFlags(flags);
            writeImageReference(out, attachment, flags);
            out.varint(_skins.at(textOf(attachment, "skin").value_or(defaultSkinName), "skin with attachments"));
            out.varint(_strings.reference(requiredText(attachment, "parent", "linked mesh")));
            out.number(numberOr(attachment, "width", 0));
            out.number(numberOr(attachment, "height", 0));
            break;
         }
         case Path:
         {
            uint8_t flags = flagOr(attachment, "closed", false) ? bit4 : 0;
            flags |= flagOr(attachment, "constantSpeed", true) ? bit5 : 0;
            flags |= isWeighted ? bit6 : 0;
            writeFlags(flags);
            writeVertices(out, vertices, vertexCount, isWeighted, key);
            const OrderedJson& lengths = listOf(attachment, "lengths");
            for (size_t i = 0; i < (vertexCount / 3); ++i)
            {
               out.number((i < lengths.size()) ? lengths[i].get<double>() : 0.0);
            }
            out.int32(colorOr(attachment, "color", defaultPathColor));
            break;
         }
         case Point:
            writeFlags(0);
            out.number(numberOr(attachment, "rotation", 0));
            out.number(numberOr(attachment, "x", 0));
            out.number(numberOr(attachment, "y", 0));
            out.int32(colorOr(attachment, "color", defaultPointColor));
            break;
         case Clipping:
         {
            writeFlags(isWeighted ? bit4 : 0);
            const std::optional<std::string> end = textOf(attachment, "end");
            // The binary format has no "no end": the front slot of the setup order comes closest.
            const uint32_t frontSlot = static_cast<uint32_t>(std::max<size_t>(_slots.size(), 1) - 1);
            out.varint(end ? _slots.at(*end, "slot") : frontSlot);
            writeVertices(out, vertices, vertexCount, isWeighted, key);
            out.int32(colorOr(attachment, "color", defaultClippingColor));
            break;
         }
         default:
            break;
      }
   }

   // The binary format stores no triangle count: readers derive it from the hull, so the hull
   // written is the one the triangles imply.
   template <typename WriteFlags>
   void writeMesh(BinaryOutput& out, const std::string& key, const OrderedJson& mesh, WriteFlags&& writeFlags)
   {
      constexpr uint8_t isWeightedFlag = 128;
      const OrderedJson& uvs = listOf(mesh, "uvs");
      const OrderedJson& vertices = listOf(mesh, "vertices");
      const OrderedJson& triangles = listOf(mesh, "triangles");
      const size_t vertexCount = uvs.size() / 2;
      const bool isWeighted = vertices.size() != uvs.size();
      const auto hull = static_cast<int64_t>(vertexCount * 2) - static_cast<int64_t>(triangles.size() / 3) - 2;
      if (((triangles.size() % 3) != 0) || (hull < 0) || (hull > static_cast<int64_t>(vertexCount)))
      {
         throw FormatError("the mesh " + key + " has triangles that do not cover its points, which only JSON keeps");
      }
      const uint8_t flags = imageReferenceFlags(mesh) | (isWeighted ? isWeightedFlag : 0);
      writeFlags(flags);
      writeImageReference(out, mesh, flags);
      out.varint(static_cast<uint32_t>(hull));
      writeVertices(out, vertices, vertexCount, isWeighted, key);
      for (const OrderedJson& value : uvs)
      {
         out.number(value.get<double>());
      }
      for (const OrderedJson& corner : triangles)
      {
         out.varint(corner.get<uint32_t>());
      }
      const OrderedJson& edges = listOf(mesh, "edges");
      out.varint(static_cast<uint32_t>(edges.size()));
      for (const OrderedJson& edge : edges)
      {
         out.varint(edge.get<uint32_t>());
      }
      out.number(numberOr(mesh, "width", 0));
      out.number(numberOr(mesh, "height", 0));
   }

   void writeEvents(BinaryOutput& out) const
   {
      const OrderedJson& events = membersOf(_root, "events");
      out.varint(static_cast<uint32_t>(events.size()));
      for (const auto& [name, event] : events.items())
      {
         out.text(name);
         out.signedVarint(static_cast<int32_t>(numberOr(event, "int", 0)));
         out.number(numberOr(event, "float", 0));
         out.text(textOf(event, "string").value_or(""));
         const std::optional<std::string> audio = textOf(event, "audio");
         out.text(audio);
         if (audio)
         {
            out.number(numberOr(event, "volume", 1));
            out.number(numberOr(event, "balance", 0));
         }
      }
   }

   void writeAnimations(BinaryOutput& out)
   {
      const OrderedJson& animations = membersOf(_root, "animations");
      out.varint(static_cast<uint32_t>(animations.size()));
      for (const auto& [name, animation] : animations.items())
      {
         out.text(name);
         try
         {
            writeAnimation(out, animation);
         }
         catch (const FormatError& error)
         {
            throw FormatError("the animation " + name + ": " + error.what());
         }
      }
   }

   static size_t bezierCount(const OrderedJson& keys, size_t channels)
   {
      size_t count = 0;
      for (size_t i = 0; (i + 1) < keys.size(); ++i)
      {
         count += (keys[i].contains("curve") && keys[i]["curve"].is_array()) ? channels : 0;
      }
      return count;
   }

   static double timeOf(const OrderedJson& key)
   {
      return numberOr(key, "time", 0);
   }

   static void writeBezierHandles(BinaryOutput& out, const OrderedJson& handles, size_t channels)
   {
      if (handles.size() < (channels * handlesPerCurve))
      {
         throw FormatError("a curve has too few handles");
      }
      for (size_t i = 0; i < (channels * handlesPerCurve); ++i)
      {
         out.number(handles[i].get<double>());
      }
   }

   static void writeCurve(BinaryOutput& out, const OrderedJson& key, size_t channels)
   {
      const auto it = key.find("curve");
      if ((it != key.end()) && it->is_array())
      {
         out.byte(Bezier);
         writeBezierHandles(out, *it, channels);
         return;
      }
      const bool isStepped = (it != key.end()) && it->is_string() && (it->get<std::string>() == "stepped");
      out.byte(isStepped ? Stepped : Linear);
   }

   // The keys of a timeline that eases between values, with the curve that leads to each key
   // after the first written after its values.
   template <typename WriteValues>
   static void writeCurveKeys(BinaryOutput& out, const OrderedJson& keys, size_t channels, WriteValues&& writeValues)
   {
      out.varint(static_cast<uint32_t>(keys.size()));
      out.varint(static_cast<uint32_t>(bezierCount(keys, channels)));
      for (size_t i = 0; i < keys.size(); ++i)
      {
         out.number(timeOf(keys[i]));
         writeValues(keys[i]);
         if (i > 0)
         {
            writeCurve(out, keys[i - 1], channels);
         }
      }
   }

   static void writeValueKeys(BinaryOutput& out, const OrderedJson& keys, const std::vector<ValueField>& fields)
   {
      writeCurveKeys(
         out,
         keys,
         fields.size(),
         [&out, &fields](const OrderedJson& key)
         {
            std::vector<double> values;
            for (const ValueField& field : fields)
            {
               const double fallback = (field.fallbackField >= 0) ? values[static_cast<size_t>(field.fallbackField)] : field.fallback;
               values.push_back(numberOr(key, field.name, fallback));
               out.number(values.back());
            }
         }
      );
   }

   size_t writeSlotTimelines(BinaryOutput& out, const OrderedJson& slots)
   {
      size_t written = 0;
      out.varint(static_cast<uint32_t>(slots.size()));
      for (const auto& [slot, timelines] : slots.items())
      {
         out.varint(_slots.at(slot, "slot"));
         const auto keyed = keyedTimelines(timelines);
         out.varint(static_cast<uint32_t>(keyed.size()));
         for (const auto& [name, keys] : keyed)
         {
            if (name == "attachment")
            {
               out.byte(slotAttachmentTimeline);
               out.varint(static_cast<uint32_t>(keys->size()));
               for (const OrderedJson& key : *keys)
               {
                  out.number(timeOf(key));
                  out.varint(_strings.reference(textOf(key, "name")));
               }
            }
            else if (name == "alpha")
            {
               out.byte(slotAlphaTimeline);
               writeCurveKeys(
                  out,
                  *keys,
                  1,
                  [&out](const OrderedJson& key)
                  { out.byte(static_cast<uint8_t>(std::lround(std::clamp(numberOr(key, "value", 0), 0.0, 1.0) * colorByteScale))); }
               );
            }
            else if (const ColorTimeline* timeline = findByName(colorTimelines(), name))
            {
               out.byte(timeline->type);
               writeCurveKeys(
                  out,
                  *keys,
                  componentCount(*timeline),
                  [&out, timeline](const OrderedJson& key)
                  {
                     for (const ColorPart& part : timeline->parts)
                     {
                        const uint32_t color = parseColor(textOf(key, part.name).value_or("ffffffff"), part.components);
                        const std::array<uint8_t, 4> bytes = colorBytes(color, part.components);
                        for (int c = 0; c < part.components; ++c)
                        {
                           out.byte(bytes[static_cast<size_t>(c)]);
                        }
                     }
                  }
               );
            }
            else
            {
               throw FormatError("the slot timeline " + name + " is not one of Spine 4");
            }
            ++written;
         }
      }
      return written;
   }

   size_t writeBoneTimelines(BinaryOutput& out, const OrderedJson& bones) const
   {
      size_t written = 0;
      out.varint(static_cast<uint32_t>(bones.size()));
      for (const auto& [bone, timelines] : bones.items())
      {
         out.varint(_bones.at(bone, "bone"));
         const auto keyed = keyedTimelines(timelines);
         out.varint(static_cast<uint32_t>(keyed.size()));
         for (const auto& [name, keys] : keyed)
         {
            if (name == "inherit")
            {
               out.byte(boneInheritTimeline);
               out.varint(static_cast<uint32_t>(keys->size()));
               for (const OrderedJson& key : *keys)
               {
                  out.number(timeOf(key));
                  out.byte(enumIndex(inheritNames, textOf(key, "inherit").value_or("normal"), "bone inherit mode"));
               }
            }
            else if (const ValueTimeline* timeline = findByName(boneTimelines(), name))
            {
               out.byte(timeline->type);
               writeValueKeys(out, *keys, timeline->fields);
            }
            else
            {
               throw FormatError("the bone timeline " + name + " is not one of Spine 4");
            }
            ++written;
         }
      }
      return written;
   }

   static void writeIkKeys(BinaryOutput& out, const OrderedJson& keys)
   {
      constexpr uint8_t hasMix = 1, hasMixValue = 2, hasSoftness = 4, isBendPositive = 8, isCompressing = 16, isStretching = 32;
      constexpr uint8_t isStepped = 64, isBezier = 128;
      constexpr size_t ikChannels = 2;  // mix and softness
      out.varint(static_cast<uint32_t>(keys.size()));
      out.varint(static_cast<uint32_t>(bezierCount(keys, ikChannels)));
      for (size_t i = 0; i < keys.size(); ++i)
      {
         const OrderedJson& key = keys[i];
         const auto mix = static_cast<float>(numberOr(key, "mix", 1));
         const auto softness = static_cast<float>(numberOr(key, "softness", 0));
         uint8_t flags = (mix != 0) ? hasMix : 0;
         flags |= ((mix != 0) && (mix != 1)) ? hasMixValue : 0;
         flags |= (softness != 0) ? hasSoftness : 0;
         flags |= flagOr(key, "bendPositive", true) ? isBendPositive : 0;
         flags |= flagOr(key, "compress", false) ? isCompressing : 0;
         flags |= flagOr(key, "stretch", false) ? isStretching : 0;
         const OrderedJson* curve = ((i > 0) && keys[i - 1].contains("curve")) ? &keys[i - 1]["curve"] : nullptr;
         if (curve != nullptr)
         {
            flags |= curve->is_array() ? isBezier : 0;
            flags |= (curve->is_string() && (curve->get<std::string>() == "stepped")) ? isStepped : 0;
         }
         out.byte(flags);
         out.number(timeOf(key));
         if ((flags & hasMixValue) != 0)
         {
            out.number(mix);
         }
         if ((flags & hasSoftness) != 0)
         {
            out.number(softness);
         }
         if ((flags & isBezier) != 0)
         {
            writeBezierHandles(out, *curve, ikChannels);
         }
      }
   }

   size_t writeConstraintKeys(BinaryOutput& out, const OrderedJson& constraints, const NameIndex& names, const char* what, bool isIk) const
   {
      std::vector<std::pair<uint32_t, const OrderedJson*>> keyed;
      for (const auto& [name, keys] : constraints.items())
      {
         if (keys.is_array() && !keys.empty())
         {
            keyed.emplace_back(names.at(name, what), &keys);
         }
      }
      out.varint(static_cast<uint32_t>(keyed.size()));
      for (const auto& [index, keys] : keyed)
      {
         out.varint(index);
         if (isIk)
         {
            writeIkKeys(out, *keys);
         }
         else
         {
            writeValueKeys(out, *keys, transformMixFields());
         }
      }
      return keyed.size();
   }

   size_t writePathTimelines(BinaryOutput& out, const OrderedJson& constraints) const
   {
      size_t written = 0;
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const auto& [path, timelines] : constraints.items())
      {
         out.varint(_paths.at(path, "path constraint"));
         const auto keyed = keyedTimelines(timelines);
         out.varint(static_cast<uint32_t>(keyed.size()));
         for (const auto& [name, keys] : keyed)
         {
            const ValueTimeline* timeline = findByName(pathTimelines(), name);
            if (timeline == nullptr)
            {
               throw FormatError("the path timeline " + name + " is not one of Spine 4");
            }
            out.byte(timeline->type);
            writeValueKeys(out, *keys, timeline->fields);
            ++written;
         }
      }
      return written;
   }

   size_t writePhysicsTimelines(BinaryOutput& out, const OrderedJson& constraints) const
   {
      size_t written = 0;
      out.varint(static_cast<uint32_t>(constraints.size()));
      for (const auto& [physics, timelines] : constraints.items())
      {
         // 0 stands for all physics constraints, which JSON names "".
         out.varint(physics.empty() ? 0 : (_physics.at(physics, "physics constraint") + 1));
         const auto keyed = keyedTimelines(timelines);
         out.varint(static_cast<uint32_t>(keyed.size()));
         for (const auto& [name, keys] : keyed)
         {
            if (name == "reset")
            {
               out.byte(physicsResetTimeline);
               out.varint(static_cast<uint32_t>(keys->size()));
               for (const OrderedJson& key : *keys)
               {
                  out.number(timeOf(key));
               }
            }
            else if (const ValueTimeline* timeline = findByName(physicsTimelines(), name))
            {
               out.byte(timeline->type);
               writeValueKeys(out, *keys, timeline->fields);
            }
            else
            {
               throw FormatError("the physics timeline " + name + " is not one of Spine 4");
            }
            ++written;
         }
      }
      return written;
   }

   static void writeDeformKeys(BinaryOutput& out, const OrderedJson& keys)
   {
      writeCurveKeys(
         out,
         keys,
         1,
         [&out](const OrderedJson& key)
         {
            const OrderedJson& vertices = listOf(key, "vertices");
            out.varint(static_cast<uint32_t>(vertices.size()));
            if (vertices.empty())
            {
               return;
            }
            out.varint(static_cast<uint32_t>(numberOr(key, "offset", 0)));
            for (const OrderedJson& value : vertices)
            {
               out.number(value.get<double>());
            }
         }
      );
   }

   static void writeSequenceKeys(BinaryOutput& out, const OrderedJson& keys)
   {
      out.varint(static_cast<uint32_t>(keys.size()));
      double lastDelay = 0;
      for (const OrderedJson& key : keys)
      {
         out.number(timeOf(key));
         const uint32_t mode = enumIndex(sequenceModeNames, textOf(key, "mode").value_or("hold"), "sequence mode");
         const auto index = static_cast<int32_t>(numberOr(key, "index", 0));
         out.int32((static_cast<uint32_t>(index) << sequenceModeBits) | mode);
         lastDelay = numberOr(key, "delay", lastDelay);
         out.number(lastDelay);
      }
   }

   // Spine 4.0 keeps deform keys in their own "deform" group; later versions under "attachments".
   static OrderedJson attachmentTimelinesOf(const OrderedJson& animation)
   {
      OrderedJson merged = membersOf(animation, "attachments");
      for (const auto& [skin, slots] : membersOf(animation, "deform").items())
      {
         for (const auto& [slot, attachments] : slots.items())
         {
            for (const auto& [attachment, keys] : attachments.items())
            {
               merged[skin][slot][attachment]["deform"] = keys;
            }
         }
      }
      return merged;
   }

   size_t writeAttachmentTimelines(BinaryOutput& out, const OrderedJson& skins)
   {
      size_t written = 0;
      out.varint(static_cast<uint32_t>(skins.size()));
      for (const auto& [skin, slots] : skins.items())
      {
         out.varint(_skins.at(skin, "skin with attachments"));
         out.varint(static_cast<uint32_t>(slots.size()));
         for (const auto& [slot, attachments] : slots.items())
         {
            out.varint(_slots.at(slot, "slot"));
            std::vector<std::tuple<std::string, std::string, const OrderedJson*>> keyed;
            for (const auto& [attachment, timelines] : attachments.items())
            {
               for (const auto& [name, keys] : keyedTimelines(timelines))
               {
                  keyed.emplace_back(attachment, name, keys);
               }
            }
            out.varint(static_cast<uint32_t>(keyed.size()));
            for (const auto& [attachment, name, keys] : keyed)
            {
               out.varint(_strings.reference(attachment));
               if (name == "deform")
               {
                  out.byte(deformTimeline);
                  writeDeformKeys(out, *keys);
               }
               else if (name == "sequence")
               {
                  out.byte(sequenceTimeline);
                  writeSequenceKeys(out, *keys);
               }
               else
               {
                  throw FormatError("the attachment timeline " + name + " is not one of Spine 4");
               }
               ++written;
            }
         }
      }
      return written;
   }

   size_t writeDrawOrder(BinaryOutput& out, const OrderedJson& keys) const
   {
      out.varint(static_cast<uint32_t>(keys.size()));
      for (const OrderedJson& key : keys)
      {
         out.number(timeOf(key));
         const OrderedJson& offsets = listOf(key, "offsets");
         out.varint(static_cast<uint32_t>(offsets.size()));
         for (const OrderedJson& offset : offsets)
         {
            out.varint(_slots.at(requiredText(offset, "slot", "draw order key"), "slot"));
            out.varint(static_cast<uint32_t>(static_cast<int32_t>(numberOr(offset, "offset", 0))));
         }
      }
      return keys.empty() ? 0 : 1;
   }

   size_t writeEventKeys(BinaryOutput& out, const OrderedJson& keys) const
   {
      out.varint(static_cast<uint32_t>(keys.size()));
      for (const OrderedJson& key : keys)
      {
         out.number(timeOf(key));
         const uint32_t index = _events.at(requiredText(key, "name", "event key"), "event");
         const EventData& data = _eventData[index];
         out.varint(index);
         out.signedVarint(static_cast<int32_t>(numberOr(key, "int", data.intValue)));
         out.number(numberOr(key, "float", data.floatValue));
         out.text(textOf(key, "string"));
         if (data.hasAudio)
         {
            out.number(numberOr(key, "volume", data.volume));
            out.number(numberOr(key, "balance", data.balance));
         }
      }
      return keys.empty() ? 0 : 1;
   }

   void writeAnimation(BinaryOutput& out, const OrderedJson& animation)
   {
      BinaryOutput body;
      size_t timelines = 0;
      timelines += writeSlotTimelines(body, membersOf(animation, "slots"));
      timelines += writeBoneTimelines(body, membersOf(animation, "bones"));
      timelines += writeConstraintKeys(body, membersOf(animation, "ik"), _ik, "IK constraint", true);
      timelines += writeConstraintKeys(body, membersOf(animation, "transform"), _transforms, "transform constraint", false);
      timelines += writePathTimelines(body, membersOf(animation, "path"));
      timelines += writePhysicsTimelines(body, membersOf(animation, "physics"));
      timelines += writeAttachmentTimelines(body, attachmentTimelinesOf(animation));
      timelines += writeDrawOrder(body, listOf(animation, "drawOrder"));
      timelines += writeEventKeys(body, listOf(animation, "events"));
      out.varint(static_cast<uint32_t>(timelines));
      out.append(body);
   }

   const OrderedJson& _root;
   StringTable _strings;
   NameIndex _bones;
   NameIndex _slots;
   NameIndex _ik;
   NameIndex _transforms;
   NameIndex _paths;
   NameIndex _physics;
   NameIndex _skins;
   NameIndex _events;
   std::vector<EventData> _eventData;
};
}  // namespace

std::expected<OrderedJson, std::string> spineJsonFromBinary(std::span<const uint8_t> bytes)
{
   try
   {
      return BinaryToJson(bytes).read();
   }
   catch (const std::exception& error)
   {
      return std::unexpected(std::string("not a Spine binary skeleton: ") + error.what());
   }
}

std::expected<std::vector<uint8_t>, std::string> spineBinaryFromJson(const OrderedJson& root)
{
   try
   {
      return JsonToBinary(root).write();
   }
   catch (const std::exception& error)
   {
      return std::unexpected(std::string("cannot be written as a binary skeleton: ") + error.what());
   }
}
