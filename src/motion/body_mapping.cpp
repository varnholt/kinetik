#include "motion/body_mapping.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <vector>

namespace
{
using Words = std::vector<std::string>;

enum class Side
{
   None,
   Left,
   Right,
   Front,
   Back
};

// The part kinds before a side is known, with the words that name them.
enum class Kind
{
   Hips,
   Torso,
   Head,
   UpperArm,
   Forearm,
   Thigh,
   Shin,
   Foot,
   None
};

struct KindPart
{
   Kind kind;
   BodyPart left;
   BodyPart right;
};

constexpr KindPart sidedParts[] = {
   {Kind::UpperArm, BodyPart::LeftUpperArm, BodyPart::RightUpperArm},
   {Kind::Forearm, BodyPart::LeftForearm, BodyPart::RightForearm},
   {Kind::Thigh, BodyPart::LeftThigh, BodyPart::RightThigh},
   {Kind::Shin, BodyPart::LeftShin, BodyPart::RightShin},
   {Kind::Foot, BodyPart::LeftFoot, BodyPart::RightFoot},
};

// Splits "upperArm_L" or "upper-arm.left" into lower-case words: upper, arm, l.
Words wordsOf(const std::string& name)
{
   Words words;
   std::string word;
   auto finish = [&]
   {
      if (!word.empty())
      {
         words.push_back(word);
         word.clear();
      }
   };
   for (size_t i = 0; i < name.size(); ++i)
   {
      const unsigned char c = static_cast<unsigned char>(name[i]);
      if (!std::isalnum(c))
      {
         finish();
         continue;
      }
      const bool startsCapitalWord = std::isupper(c) && (i > 0) && std::islower(static_cast<unsigned char>(name[i - 1]));
      if (startsCapitalWord)
      {
         finish();
      }
      word.push_back(static_cast<char>(std::tolower(c)));
   }
   finish();
   return words;
}

bool has(const Words& words, const char* word)
{
   return std::ranges::find(words, word) != words.end();
}

bool joinedHas(const Words& words, const char* text)
{
   std::string joined;
   for (const std::string& w : words)
   {
      joined += w;
   }
   return joined.find(text) != std::string::npos;
}

Side sideOf(const Words& words)
{
   if (has(words, "left") || has(words, "l"))
   {
      return Side::Left;
   }
   if (has(words, "right") || has(words, "r"))
   {
      return Side::Right;
   }
   if (has(words, "front") || has(words, "near"))
   {
      return Side::Front;
   }
   if (has(words, "back") || has(words, "far") || has(words, "rear"))
   {
      return Side::Back;
   }
   return Side::None;
}

bool isLowerPart(const Words& words)
{
   return has(words, "lower") || has(words, "fore") || joinedHas(words, "forearm") || joinedHas(words, "lowerarm") ||
          joinedHas(words, "lowerleg");
}

Kind kindOf(const Words& words)
{
   if (joinedHas(words, "hair") || has(words, "ik"))
   {
      return Kind::None;
   }
   if (joinedHas(words, "foot") || joinedHas(words, "feet") || joinedHas(words, "boot") || joinedHas(words, "shoe"))
   {
      return Kind::Foot;
   }
   if (joinedHas(words, "shin") || joinedHas(words, "calf") || joinedHas(words, "lowerleg") || joinedHas(words, "knee"))
   {
      return Kind::Shin;
   }
   if (joinedHas(words, "thigh") || joinedHas(words, "femur") || joinedHas(words, "leg"))
   {
      return isLowerPart(words) ? Kind::Shin : Kind::Thigh;
   }
   if (joinedHas(words, "arm") || joinedHas(words, "humerus") || joinedHas(words, "elbow"))
   {
      return (isLowerPart(words) || joinedHas(words, "elbow")) ? Kind::Forearm : Kind::UpperArm;
   }
   if (has(words, "head") || has(words, "skull"))
   {
      return Kind::Head;
   }
   if (has(words, "pelvis") || has(words, "hips") || has(words, "hip"))
   {
      return Kind::Hips;
   }
   if (has(words, "torso") || has(words, "spine") || has(words, "chest") || has(words, "body") || has(words, "trunk"))
   {
      return Kind::Torso;
   }
   return Kind::None;
}

std::optional<BodyPart> unsidedPart(Kind kind)
{
   switch (kind)
   {
      case Kind::Hips:
         return BodyPart::Hips;
      case Kind::Torso:
         return BodyPart::Torso;
      case Kind::Head:
         return BodyPart::Head;
      default:
         return std::nullopt;
   }
}

const KindPart* sidedPart(Kind kind)
{
   const auto it = std::ranges::find(sidedParts, kind, &KindPart::kind);
   return (it == std::end(sidedParts)) ? nullptr : &*it;
}

// Left or right for a named side; front and back depend on which side faces the camera.
std::optional<bool> isLeft(Side side, NearSide nearSide)
{
   switch (side)
   {
      case Side::Left:
         return true;
      case Side::Right:
         return false;
      case Side::Front:
         return nearSide == NearSide::Left;
      case Side::Back:
         return nearSide == NearSide::Right;
      case Side::None:
         break;
   }
   return std::nullopt;
}

// The draw position of the bone's frontmost part: in a side view, the near limb is drawn later.
int drawDepth(const Rig& rig, int bone)
{
   int depth = -1;
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      if (rig.isDescendant(rig.slots[slot].bone, bone))
      {
         depth = std::max(depth, static_cast<int>(slot));
      }
   }
   return depth;
}

int firstChild(const Rig& rig, int bone)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      if ((rig.bones[i].parent == bone) && !rig.isIkTarget(static_cast<int>(i)))
      {
         return static_cast<int>(i);
      }
   }
   return unmapped;
}

void assignIfFree(BodyMapping& mapping, BodyPart part, int bone)
{
   if ((mapping[part] == unmapped) && (bone != unmapped))
   {
      mapping[part] = bone;
   }
}

// Bones named like a limb but without a side: the one drawn in front belongs to the near side.
void mapUnsidedLimbs(const Rig& rig, BodyMapping& mapping, const KindPart& kindPart, std::vector<int> bones, NearSide nearSide)
{
   std::ranges::sort(bones, [&](int a, int b) { return drawDepth(rig, a) > drawDepth(rig, b); });
   const BodyPart nearPart = (nearSide == NearSide::Left) ? kindPart.left : kindPart.right;
   const BodyPart farPart = (nearSide == NearSide::Left) ? kindPart.right : kindPart.left;
   for (const int bone : bones)
   {
      if (mapping[nearPart] == unmapped)
      {
         mapping[nearPart] = bone;
      }
      else
      {
         assignIfFree(mapping, farPart, bone);
      }
   }
}

// Limbs whose lower bones have other names: the forearm hangs below the upper arm, and so on.
void mapLimbsByHierarchy(const Rig& rig, BodyMapping& mapping)
{
   constexpr std::pair<BodyPart, BodyPart> chains[] = {
      {BodyPart::LeftUpperArm, BodyPart::LeftForearm},
      {BodyPart::RightUpperArm, BodyPart::RightForearm},
      {BodyPart::LeftThigh, BodyPart::LeftShin},
      {BodyPart::RightThigh, BodyPart::RightShin},
      {BodyPart::LeftShin, BodyPart::LeftFoot},
      {BodyPart::RightShin, BodyPart::RightFoot},
   };
   for (const auto& [upper, lower] : chains)
   {
      if (mapping[upper] != unmapped)
      {
         assignIfFree(mapping, lower, firstChild(rig, mapping[upper]));
      }
   }
}
}  // namespace

const BodyPartInfo& bodyPartInfo(BodyPart part)
{
   static const std::array<BodyPartInfo, bodyPartCount> infos = {{
      {"Hips", Joint::HipCentre, Joint::Neck, RestDirection::Up},
      {"Torso", Joint::HipCentre, Joint::Neck, RestDirection::Up},
      {"Head", Joint::Neck, Joint::HeadTop, RestDirection::Up},
      {"Left upper arm", Joint::LeftShoulder, Joint::LeftElbow, RestDirection::AlongBone},
      {"Left forearm", Joint::LeftElbow, Joint::LeftWrist, RestDirection::AlongBone},
      {"Right upper arm", Joint::RightShoulder, Joint::RightElbow, RestDirection::AlongBone},
      {"Right forearm", Joint::RightElbow, Joint::RightWrist, RestDirection::AlongBone},
      {"Left thigh", Joint::LeftHip, Joint::LeftKnee, RestDirection::AlongBone},
      {"Left shin", Joint::LeftKnee, Joint::LeftAnkle, RestDirection::AlongBone},
      {"Right thigh", Joint::RightHip, Joint::RightKnee, RestDirection::AlongBone},
      {"Right shin", Joint::RightKnee, Joint::RightAnkle, RestDirection::AlongBone},
      {"Left foot", Joint::LeftHeel, Joint::LeftBigToe, RestDirection::Forward},
      {"Right foot", Joint::RightHeel, Joint::RightBigToe, RestDirection::Forward},
   }};
   return infos[static_cast<size_t>(part)];
}

int BodyMapping::mappedCount() const
{
   return static_cast<int>(std::ranges::count_if(bones, [](int bone) { return bone != unmapped; }));
}

BodyMapping autoMapBody(const Rig& rig, NearSide nearSide)
{
   BodyMapping mapping;
   std::vector<std::vector<int>> unsided(std::size(sidedParts));
   // Parents come before their children, so the first match of a kind is the one highest up.
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      if (rig.isIkTarget(bone))
      {
         continue;
      }
      const Words words = wordsOf(rig.bones[i].name);
      const Kind kind = kindOf(words);
      if (const auto part = unsidedPart(kind))
      {
         assignIfFree(mapping, *part, bone);
         continue;
      }
      const KindPart* kindPart = sidedPart(kind);
      if (kindPart == nullptr)
      {
         continue;
      }
      if (const auto left = isLeft(sideOf(words), nearSide))
      {
         assignIfFree(mapping, *left ? kindPart->left : kindPart->right, bone);
      }
      else
      {
         unsided[static_cast<size_t>(kindPart - std::begin(sidedParts))].push_back(bone);
      }
   }
   for (size_t k = 0; k < unsided.size(); ++k)
   {
      mapUnsidedLimbs(rig, mapping, sidedParts[k], unsided[k], nearSide);
   }
   mapLimbsByHierarchy(rig, mapping);
   // Without a hip bone the torso's parent carries the body, unless that is the rig's root.
   if ((mapping[BodyPart::Hips] == unmapped) && (mapping[BodyPart::Torso] != unmapped))
   {
      const int parent = rig.bones[mapping[BodyPart::Torso]].parent;
      mapping[BodyPart::Hips] = (parent > 0) ? parent : mapping[BodyPart::Torso];
   }
   return mapping;
}
