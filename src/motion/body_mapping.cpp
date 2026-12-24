#include "motion/body_mapping.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <optional>
#include <span>
#include <string>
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
   Hand,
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
   {Kind::Hand, BodyPart::LeftHand, BodyPart::RightHand},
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
   // fingers are mapped on their own (see mapFingers), also when named after their hand
   if (joinedHas(words, "hair") || has(words, "ik") || joinedHas(words, "finger") || joinedHas(words, "thumb") ||
       joinedHas(words, "pinky") || joinedHas(words, "pinkie"))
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
   if (has(words, "hand") || has(words, "hands") || has(words, "palm") || has(words, "wrist"))
   {
      return Kind::Hand;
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

// The finger a bone is named after: "thumb_L", "finger_index.R", "pinky 01".
std::optional<Finger> fingerOf(const Words& words)
{
   if (joinedHas(words, "thumb"))
   {
      return Finger::Thumb;
   }
   if (has(words, "index") || joinedHas(words, "pointer"))
   {
      return Finger::Index;
   }
   if (has(words, "middle"))
   {
      return Finger::Middle;
   }
   if (has(words, "ring"))
   {
      return Finger::Ring;
   }
   if (has(words, "little") || joinedHas(words, "pinky") || joinedHas(words, "pinkie"))
   {
      return Finger::Little;
   }
   return std::nullopt;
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
// The hand a bone hangs from, by the arm or hand bones above it.
std::optional<Hand> handAbove(const Rig& rig, const BodyMapping& mapping, int bone)
{
   for (const Hand hand : {Hand::Left, Hand::Right})
   {
      const BodyPart arm = (hand == Hand::Left) ? BodyPart::LeftForearm : BodyPart::RightForearm;
      for (const BodyPart part : {handPart(hand), arm})
      {
         if ((mapping[part] != unmapped) && rig.isDescendant(bone, mapping[part]))
         {
            return hand;
         }
      }
   }
   return std::nullopt;
}

// Fingers by name: the first bone of a finger is its segment at the palm, its children the
// segments further out, whatever they are called.
void mapFingers(const Rig& rig, BodyMapping& mapping, NearSide nearSide)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const Words words = wordsOf(rig.bones[i].name);
      const auto finger = fingerOf(words);
      if (!finger || rig.isIkTarget(bone) || (kindOf(words) != Kind::None))
      {
         continue;
      }
      auto hand = handAbove(rig, mapping, bone);
      if (!hand)
      {
         if (const auto left = isLeft(sideOf(words), nearSide))
         {
            hand = *left ? Hand::Left : Hand::Right;
         }
      }
      if (!hand || (mapping[fingerPart(*hand, *finger, 0)] != unmapped))
      {
         continue;
      }
      int segmentBone = bone;
      for (int segment = 0; (segment < segmentsPerFinger) && (segmentBone != unmapped); ++segment)
      {
         assignIfFree(mapping, fingerPart(*hand, *finger, segment), segmentBone);
         segmentBone = firstChild(rig, segmentBone);
      }
   }
}

const char* fingerName(Finger finger)
{
   constexpr const char* names[] = {"thumb", "index", "middle", "ring", "little"};
   return names[static_cast<size_t>(finger)];
}

std::vector<BodyPartInfo> makeBodyPartInfos()
{
   std::vector<BodyPartInfo> infos = {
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
      {"Left hand", Joint::LeftWrist, fingerJoint(Hand::Left, Finger::Middle, 0), RestDirection::AlongBone},
      {"Right hand", Joint::RightWrist, fingerJoint(Hand::Right, Finger::Middle, 0), RestDirection::AlongBone},
   };
   // the labels live as long as the table, which lives as long as the program
   static std::deque<std::string> labels;
   for (const Hand hand : {Hand::Left, Hand::Right})
   {
      for (int finger = 0; finger < fingerCount; ++finger)
      {
         for (int segment = 0; segment < segmentsPerFinger; ++segment)
         {
            const Finger f = static_cast<Finger>(finger);
            labels.push_back(std::string((hand == Hand::Left) ? "Left " : "Right ") + fingerName(f) + " " + std::to_string(segment + 1));
            infos.push_back(
               {labels.back().c_str(), fingerJoint(hand, f, segment), fingerJoint(hand, f, segment + 1), RestDirection::AlongBone}
            );
         }
      }
   }
   return infos;
}
}  // namespace

const BodyPartInfo& bodyPartInfo(BodyPart part)
{
   static const std::vector<BodyPartInfo> infos = makeBodyPartInfos();
   return infos[static_cast<size_t>(part)];
}

int BodyMapping::mappedCount() const
{
   return static_cast<int>(std::ranges::count_if(bones, [](int bone) { return bone != unmapped; }));
}

bool BodyMapping::mapsHands() const
{
   return std::ranges::any_of(std::span(bones).subspan(static_cast<size_t>(BodyPart::LeftHand)), [](int bone) { return bone != unmapped; });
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
   mapFingers(rig, mapping, nearSide);
   // Without a hip bone the torso's parent carries the body, unless that is the rig's root.
   if ((mapping[BodyPart::Hips] == unmapped) && (mapping[BodyPart::Torso] != unmapped))
   {
      const int parent = rig.bones[mapping[BodyPart::Torso]].parent;
      mapping[BodyPart::Hips] = (parent > 0) ? parent : mapping[BodyPart::Torso];
   }
   return mapping;
}
