#include "core/retarget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>

#include "core/pose.h"

namespace
{
// Below this a length counts as missing (a bone without length, a rig without legs).
constexpr double minimumLength = 1e-6;

// Words of bone names, lower case: "L_UpperArm2" gives "l", "upper", "arm", "2".
std::vector<std::string> nameWords(const std::string& name)
{
   std::vector<std::string> words;
   std::string word;
   const auto finishWord = [&]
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
         finishWord();
         continue;
      }
      const bool startsWord = std::isupper(c) && (i > 0) && std::islower(static_cast<unsigned char>(name[i - 1]));
      const bool startsNumber = std::isdigit(c) && !word.empty() && !std::isdigit(static_cast<unsigned char>(word.back()));
      if (startsWord || startsNumber)
      {
         finishWord();
      }
      word.push_back(static_cast<char>(std::tolower(c)));
   }
   finishWord();
   return words;
}

// The common words for a side or a body part in bone names, each with its one spelling here.
const std::map<std::string, std::string>& wordSynonyms()
{
   static const std::map<std::string, std::string> synonyms{
      {"l", "left"},        {"lt", "left"},           {"left", "left"},        {"r", "right"},
      {"rt", "right"},      {"right", "right"},       {"front", "front"},      {"fr", "front"},
      {"near", "front"},    {"back", "back"},         {"bk", "back"},          {"rear", "back"},
      {"far", "back"},      {"upperarm", "upperarm"}, {"humerus", "upperarm"}, {"shoulder", "upperarm"},
      {"arm", "upperarm"},  {"forearm", "forearm"},   {"lowerarm", "forearm"}, {"elbow", "forearm"},
      {"hand", "hand"},     {"glove", "hand"},        {"palm", "hand"},        {"wrist", "hand"},
      {"thigh", "thigh"},   {"upperleg", "thigh"},    {"leg", "thigh"},        {"shin", "shin"},
      {"calf", "shin"},     {"lowerleg", "shin"},     {"knee", "shin"},        {"foot", "foot"},
      {"feet", "foot"},     {"boot", "foot"},         {"shoe", "foot"},        {"ankle", "foot"},
      {"pelvis", "pelvis"}, {"hip", "pelvis"},        {"hips", "pelvis"},      {"torso", "torso"},
      {"chest", "torso"},   {"spine", "torso"},       {"body", "torso"},       {"trunk", "torso"},
      {"head", "head"},     {"skull", "head"},        {"neck", "neck"},        {"target", "ik"},
      {"ik", "ik"},         {"ctrl", "ik"},           {"control", "ik"},       {"handle", "ik"}
   };
   return synonyms;
}

// "upper" + "arm" and the like as one word, so both spellings meet.
std::vector<std::string> joinLimbWords(const std::vector<std::string>& words)
{
   static const std::map<std::string, std::string> upperWords{
      {"upper", "upper"}, {"up", "upper"}, {"lower", "lower"}, {"low", "lower"}, {"fore", "lower"}
   };
   std::vector<std::string> joined;
   for (size_t i = 0; i < words.size(); ++i)
   {
      const auto level = upperWords.find(words[i]);
      const bool isLimbNext = (i + 1 < words.size()) && ((words[i + 1] == "arm") || (words[i + 1] == "leg"));
      if ((level != upperWords.end()) && isLimbNext)
      {
         joined.push_back(level->second + words[i + 1]);
         ++i;
         continue;
      }
      joined.push_back(words[i]);
   }
   return joined;
}

// A bone name reduced to its meaning: words with one spelling for each side and body part.
std::vector<std::string> nameMeanings(const std::string& name)
{
   std::vector<std::string> meanings;
   for (const std::string& word : joinLimbWords(nameWords(name)))
   {
      const auto synonym = wordSynonyms().find(word);
      meanings.push_back((synonym != wordSynonyms().end()) ? synonym->second : word);
   }
   return meanings;
}

bool hasMeaning(const std::vector<std::string>& meanings, const std::string& meaning)
{
   return std::ranges::find(meanings, meaning) != meanings.end();
}

enum class Limb
{
   Arm,
   Leg,
   Other
};

Limb limbOf(const std::vector<std::string>& meanings)
{
   for (const std::string& meaning : meanings)
   {
      if ((meaning == "upperarm") || (meaning == "forearm") || (meaning == "hand"))
      {
         return Limb::Arm;
      }
      if ((meaning == "thigh") || (meaning == "shin") || (meaning == "foot"))
      {
         return Limb::Leg;
      }
   }
   return Limb::Other;
}

// How names are compared. Side views name limbs front and back, front views left and right; which
// side the front limb is on is read from the pictures, per limb, as the drawings may differ.
struct SideReading
{
   bool isFrontAsSide = false;  // false: sides as written
   bool isFrontArmLeft = true;
   bool isFrontLegLeft = true;
};

// Limbs whose left and right the target names the other way round than the source, judged by
// where they are drawn.
struct SwappedSides
{
   bool isArmSwapped = false;
   bool isLegSwapped = false;

   bool has(Limb limb) const
   {
      return ((limb == Limb::Arm) && isArmSwapped) || ((limb == Limb::Leg) && isLegSwapped);
   }
};

bool hasSide(const std::vector<std::string>& meanings)
{
   return hasMeaning(meanings, "left") || hasMeaning(meanings, "right");
}

// The meanings of a target bone name as the source names that side.
std::vector<std::string> withSidesSwapped(std::vector<std::string> meanings, const SwappedSides& swapped)
{
   if (!swapped.has(limbOf(meanings)))
   {
      return meanings;
   }
   for (std::string& meaning : meanings)
   {
      if ((meaning == "left") || (meaning == "right"))
      {
         meaning = (meaning == "left") ? "right" : "left";
      }
   }
   return meanings;
}

// Bone name meanings in one string: sorted words with one spelling for each side and body part.
std::string canonicalName(std::vector<std::string> words, const SideReading& sides)
{
   if (sides.isFrontAsSide)
   {
      const Limb limb = limbOf(words);
      const bool isFrontLeft = (limb == Limb::Arm) ? sides.isFrontArmLeft : (limb == Limb::Leg) ? sides.isFrontLegLeft : true;
      for (std::string& word : words)
      {
         if ((word == "front") || (word == "back"))
         {
            word = ((word == "front") == isFrontLeft) ? "left" : "right";
         }
      }
   }
   std::ranges::sort(words);
   std::string canonical;
   for (const std::string& word : words)
   {
      canonical += word + " ";
   }
   return canonical;
}

// Below this share of the character's height apart, two sides of a limb count as drawn in one place.
constexpr double sideSeparationShare = 0.05;

// Where one side of a limb lies across the picture in the setup pose: the mean x of its bone tips.
std::optional<double> sideX(const Rig& rig, const WorldPose& world, Limb limb, const std::string& side)
{
   double sum = 0;
   int count = 0;
   for (size_t b = 0; b < rig.bones.size(); ++b)
   {
      const std::vector<std::string> meanings = nameMeanings(rig.bones[b].name);
      if ((limbOf(meanings) == limb) && hasMeaning(meanings, side))
      {
         sum += world.tip(static_cast<int>(b), rig.bones[b].length).x;
         ++count;
      }
   }
   return (count > 0) ? std::optional<double>(sum / count) : std::nullopt;
}

double rigHeight(const Rig& rig)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   double low = 0;
   double high = 0;
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      for (const Vec2 point : {world.origin(static_cast<int>(i)), world.tip(static_cast<int>(i), rig.bones[i].length)})
      {
         low = std::min(low, point.y);
         high = std::max(high, point.y);
      }
   }
   return high - low;
}

// Which way two sides of a limb lie across the picture: -1 first on the left, 1 first on the
// right, 0 too close to tell or missing.
int sideOrder(const Rig& rig, Limb limb, const std::string& first, const std::string& second)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   const std::optional<double> firstX = sideX(rig, world, limb, first);
   const std::optional<double> secondX = sideX(rig, world, limb, second);
   if (!firstX || !secondX || (std::abs(*firstX - *secondX) < sideSeparationShare * rigHeight(rig)))
   {
      return 0;
   }
   return (*firstX < *secondX) ? -1 : 1;
}

// The front limb is the left one, by convention, unless the drawings show it on the right's side.
// A mirrored source is compared as its mirror image.
bool isFrontLeft(const Rig& source, const Rig& target, Limb limb, bool isMirrored)
{
   const int sourceSign = isMirrored ? -1 : 1;
   int frontOrder = sourceSign * sideOrder(source, limb, "front", "back");
   int leftOrder = sideOrder(target, limb, "left", "right");
   if ((frontOrder == 0) || (leftOrder == 0))
   {
      frontOrder = sideOrder(target, limb, "front", "back");
      leftOrder = sourceSign * sideOrder(source, limb, "left", "right");
   }
   return (frontOrder == 0) || (leftOrder == 0) || (frontOrder == leftOrder);
}

SideReading frontAsSide(const Rig& source, const Rig& target, bool isMirrored)
{
   return {
      .isFrontAsSide = true,
      .isFrontArmLeft = isFrontLeft(source, target, Limb::Arm, isMirrored),
      .isFrontLegLeft = isFrontLeft(source, target, Limb::Leg, isMirrored)
   };
}

// A limb is swapped when its left lies on the other side of its right than on the (mirrored) source.
SwappedSides swappedSides(const Rig& source, const Rig& target, bool isMirrored)
{
   const int sourceSign = isMirrored ? -1 : 1;
   const auto isSwapped = [&](Limb limb)
   {
      const int sourceOrder = sourceSign * sideOrder(source, limb, "left", "right");
      const int targetOrder = sideOrder(target, limb, "left", "right");
      return (sourceOrder != 0) && (targetOrder != 0) && (sourceOrder != targetOrder);
   };
   return {.isArmSwapped = isSwapped(Limb::Arm), .isLegSwapped = isSwapped(Limb::Leg)};
}

bool isSourceBoneTaken(const BoneMapping& mapping, int sourceBone)
{
   return std::ranges::find(mapping.sourceOf, sourceBone) != mapping.sourceOf.end();
}

// Equal names, or with `sides`, names that mean the same. Target sides in `swapped` limbs are read
// the other way round.
void matchByName(const Rig& source, const Rig& target, BoneMapping& mapping, std::optional<SideReading> sides, const SwappedSides& swapped)
{
   for (size_t t = 0; t < target.bones.size(); ++t)
   {
      if (mapping.sourceOf[t] >= 0)
      {
         continue;
      }
      const std::vector<std::string> targetMeanings = nameMeanings(target.bones[t].name);
      const bool isSideSwapped = swapped.has(limbOf(targetMeanings)) && hasSide(targetMeanings);
      const std::string targetName = sides ? canonicalName(withSidesSwapped(targetMeanings, swapped), *sides) : target.bones[t].name;
      for (size_t s = 0; s < source.bones.size(); ++s)
      {
         const int sourceBone = static_cast<int>(s);
         const bool isSame = sides ? (canonicalName(nameMeanings(source.bones[s].name), *sides) == targetName)
                                   : (!isSideSwapped && (source.bones[s].name == targetName));
         if (isSame && !isSourceBoneTaken(mapping, sourceBone))
         {
            mapping.sourceOf[t] = sourceBone;
            mapping.reasons[t] = sides ? BoneMatchReason::SimilarName : BoneMatchReason::Name;
            break;
         }
      }
   }
}

// --- facing and places ------------------------------------------------------------------------

// Below this, bones point too little sideways to tell which way a character faces.
constexpr double facingEvidence = 0.25;
// A target faces the other way when its mirrored picture lies this much closer to the source's.
constexpr double mirroredShare = 0.5;
// Bones whose parents' matches do not hold them are this much further away, in character heights.
constexpr double otherBranchDistance = 0.3;
// How much a different place in the draw order (back 0 to front 1) counts, in character heights.
constexpr double drawDepthWeight = 0.1;
// Bones further apart than this, in character heights, are not matched by their place.
constexpr double maximumPlaceDistance = 0.4;

const std::set<std::string>& sideWords()
{
   static const std::set<std::string> sides{"left", "right", "front", "back", "ik"};
   return sides;
}

// The body part a bone name names, without its side ("foot" for foot_L and RightFoot); empty for
// names of no known body part.
std::string bodyPartOf(const std::string& name)
{
   std::vector<std::string> parts;
   for (const std::string& meaning : nameMeanings(name))
   {
      const bool isBodyPart = std::ranges::any_of(wordSynonyms(), [&](const auto& synonym) { return synonym.second == meaning; });
      if (isBodyPart && !sideWords().contains(meaning))
      {
         parts.push_back(meaning);
      }
   }
   std::ranges::sort(parts);
   std::string part;
   for (const std::string& word : parts)
   {
      part += word + " ";
   }
   return part;
}

// How far each named body part points to the right in the setup pose (-1 left .. 1 right), the
// mean over its sides, so the two arms of a front view cancel out and the feet of a side view do not.
std::map<std::string, double> partDirections(const Rig& rig)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   std::map<std::string, std::pair<double, int>> sums;
   for (size_t b = 0; b < rig.bones.size(); ++b)
   {
      const int bone = static_cast<int>(b);
      const double length = rig.bones[b].length;
      const std::string part = bodyPartOf(rig.bones[b].name);
      if (part.empty() || (length <= minimumLength))
      {
         continue;
      }
      const Vec2 along = world.tip(bone, length) - world.origin(bone);
      auto& [sum, count] = sums[part];
      sum += along.x / std::max(lengthOf(along), minimumLength);
      ++count;
   }
   std::map<std::string, double> directions;
   for (const auto& [part, sum] : sums)
   {
      directions[part] = sum.first / sum.second;
   }
   return directions;
}

// Whether the body parts both rigs name point the other way on the target; nullopt when they
// point too little sideways to tell.
std::optional<bool> facesOtherWayByParts(const Rig& source, const Rig& target)
{
   const std::map<std::string, double> targetDirections = partDirections(target);
   double agreement = 0;
   for (const auto& [part, direction] : partDirections(source))
   {
      const auto other = targetDirections.find(part);
      if (other != targetDirections.end())
      {
         agreement += direction * other->second;
      }
   }
   if (std::abs(agreement) < facingEvidence)
   {
      return std::nullopt;
   }
   return agreement < 0;
}

// Where a rig's bones are drawn in its setup pose, in its height from the middle bottom of its
// picture, so characters of any size compare; mirrored ones from right to left.
struct BonePlaces
{
   std::vector<Vec2> origins;
   std::vector<Vec2> tips;
};

BonePlaces bonePlaces(const Rig& rig, bool isMirrored)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   BonePlaces places;
   Vec2 low{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
   Vec2 high{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
   for (size_t b = 0; b < rig.bones.size(); ++b)
   {
      places.origins.push_back(world.origin(static_cast<int>(b)));
      places.tips.push_back(world.tip(static_cast<int>(b), rig.bones[b].length));
      for (const Vec2 point : {places.origins.back(), places.tips.back()})
      {
         low = {std::min(low.x, point.x), std::min(low.y, point.y)};
         high = {std::max(high.x, point.x), std::max(high.y, point.y)};
      }
   }
   const double height = std::max(high.y - low.y, minimumLength);
   const double middle = (low.x + high.x) * 0.5;
   const double sign = isMirrored ? -1.0 : 1.0;
   for (std::vector<Vec2>* points : {&places.origins, &places.tips})
   {
      for (Vec2& point : *points)
      {
         point = {sign * (point.x - middle) / height, (point.y - low.y) / height};
      }
   }
   return places;
}

// How far apart two bones are drawn, in character heights: their pivots and their tips.
double placeDistance(const BonePlaces& a, int boneA, const BonePlaces& b, int boneB)
{
   const auto ia = static_cast<size_t>(boneA);
   const auto ib = static_cast<size_t>(boneB);
   return (lengthOf(a.origins[ia] - b.origins[ib]) + lengthOf(a.tips[ia] - b.tips[ib])) * 0.5;
}

// The mean distance from each bone of one picture to the nearest bone of the other, both ways.
double pictureDistance(const BonePlaces& a, const BonePlaces& b)
{
   const auto nearestSum = [](const BonePlaces& from, const BonePlaces& to)
   {
      double sum = 0;
      for (size_t i = 0; i < from.origins.size(); ++i)
      {
         double nearest = std::numeric_limits<double>::max();
         for (size_t j = 0; j < to.origins.size(); ++j)
         {
            nearest = std::min(nearest, placeDistance(from, static_cast<int>(i), to, static_cast<int>(j)));
         }
         sum += nearest;
      }
      return sum;
   };
   const size_t count = a.origins.size() + b.origins.size();
   return (count > 0) ? ((nearestSum(a, b) + nearestSum(b, a)) / static_cast<double>(count)) : 0.0;
}

// A target faces the other way when its named body parts point the other way, or, without such
// names, when its picture is clearly closer to the source's mirror image than to the source.
bool facesOtherWay(const Rig& source, const Rig& target)
{
   if (const std::optional<bool> byParts = facesOtherWayByParts(source, target))
   {
      return *byParts;
   }
   const BonePlaces targetPlaces = bonePlaces(target, false);
   const double straight = pictureDistance(bonePlaces(source, false), targetPlaces);
   const double mirrored = pictureDistance(bonePlaces(source, true), targetPlaces);
   return (straight > minimumLength) && (mirrored < mirroredShare * straight);
}

// By bone: where its first part is drawn, from 0 at the back to 1 at the front; -1 without parts.
std::vector<double> drawDepths(const Rig& rig)
{
   std::vector<double> depths(rig.bones.size(), -1.0);
   const double last = std::max(static_cast<double>(rig.slots.size()) - 1.0, 1.0);
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      double& depth = depths[static_cast<size_t>(rig.slots[slot].bone)];
      if (depth < 0)
      {
         depth = static_cast<double>(slot) / last;
      }
   }
   return depths;
}

// The nearest ancestor of `bone` with a match, or -1.
int matchedAncestor(const Rig& rig, const BoneMapping& mapping, int bone)
{
   for (int b = rig.bones[static_cast<size_t>(bone)].parent; b >= 0; b = rig.bones[static_cast<size_t>(b)].parent)
   {
      if (mapping.sourceOf[static_cast<size_t>(b)] >= 0)
      {
         return b;
      }
   }
   return -1;
}

// Bones of any names drawn in the same place: the closest pair first, each below the match of its
// parent (or far closer than any other), in the same place of the draw order, IK targets with IK targets.
void matchByPlace(const Rig& source, const Rig& target, BoneMapping& mapping)
{
   const BonePlaces sourcePlaces = bonePlaces(source, mapping.isMirrored);
   const BonePlaces targetPlaces = bonePlaces(target, false);
   const std::vector<double> sourceDepths = drawDepths(source);
   const std::vector<double> targetDepths = drawDepths(target);
   std::vector<char> isTaken(source.bones.size(), 0);
   for (const int sourceBone : mapping.sourceOf)
   {
      if (sourceBone >= 0)
      {
         isTaken[static_cast<size_t>(sourceBone)] = 1;
      }
   }
   const auto distance = [&](int t, int s)
   {
      const int ancestor = matchedAncestor(target, mapping, t);
      const int sourceAncestor = (ancestor >= 0) ? mapping.sourceOf[static_cast<size_t>(ancestor)] : -1;
      const bool isSameBranch = (sourceAncestor < 0) || ((s != sourceAncestor) && source.isDescendant(s, sourceAncestor));
      const double sourceDepth = sourceDepths[static_cast<size_t>(s)];
      const double targetDepth = targetDepths[static_cast<size_t>(t)];
      const double depth = ((sourceDepth >= 0) && (targetDepth >= 0)) ? std::abs(sourceDepth - targetDepth) : 0.0;
      return placeDistance(targetPlaces, t, sourcePlaces, s) + (isSameBranch ? 0.0 : otherBranchDistance) + (drawDepthWeight * depth);
   };
   while (true)
   {
      int bestTarget = -1;
      int bestSource = -1;
      double bestDistance = maximumPlaceDistance;
      for (size_t t = 0; t < target.bones.size(); ++t)
      {
         const int targetBone = static_cast<int>(t);
         if (mapping.sourceOf[t] >= 0)
         {
            continue;
         }
         for (size_t s = 0; s < source.bones.size(); ++s)
         {
            const int sourceBone = static_cast<int>(s);
            if ((isTaken[s] != 0) || (source.isIkTarget(sourceBone) != target.isIkTarget(targetBone)))
            {
               continue;
            }
            const double candidate = distance(targetBone, sourceBone);
            if (candidate < bestDistance)
            {
               bestTarget = targetBone;
               bestSource = sourceBone;
               bestDistance = candidate;
            }
         }
      }
      if (bestTarget < 0)
      {
         return;
      }
      mapping.sourceOf[static_cast<size_t>(bestTarget)] = bestSource;
      mapping.reasons[static_cast<size_t>(bestTarget)] = BoneMatchReason::Position;
      isTaken[static_cast<size_t>(bestSource)] = 1;
   }
}

// --- IK and hierarchy -------------------------------------------------------------------------

// The source IK constraint that drives the same bones as target constraint `targetIk`, or -1.
int matchingIkConstraint(const Rig& source, const Rig& target, const BoneMapping& mapping, int targetIk)
{
   const IkConstraintData& wanted = target.ikConstraints[static_cast<size_t>(targetIk)];
   const int byName = source.findIkConstraint(wanted.name);
   if (byName >= 0)
   {
      return byName;
   }
   for (size_t s = 0; s < source.ikConstraints.size(); ++s)
   {
      const IkConstraintData& candidate = source.ikConstraints[s];
      const bool isSameChain =
         (candidate.bones.size() == wanted.bones.size()) &&
         std::ranges::equal(
            wanted.bones,
            candidate.bones,
            [&](int targetBone, int sourceBone) { return mapping.sourceOf[static_cast<size_t>(targetBone)] == sourceBone; }
         );
      if (isSameChain)
      {
         return static_cast<int>(s);
      }
   }
   return -1;
}

void matchIkTargets(const Rig& source, const Rig& target, BoneMapping& mapping)
{
   for (size_t i = 0; i < target.ikConstraints.size(); ++i)
   {
      const int targetBone = target.ikConstraints[i].target;
      const int sourceIk = matchingIkConstraint(source, target, mapping, static_cast<int>(i));
      if ((sourceIk < 0) || (mapping.sourceOf[static_cast<size_t>(targetBone)] >= 0))
      {
         continue;
      }
      const int sourceBone = source.ikConstraints[static_cast<size_t>(sourceIk)].target;
      if (!isSourceBoneTaken(mapping, sourceBone))
      {
         mapping.sourceOf[static_cast<size_t>(targetBone)] = sourceBone;
         mapping.reasons[static_cast<size_t>(targetBone)] = BoneMatchReason::IkTarget;
      }
   }
}

double worldDirection(const WorldPose& world, int bone)
{
   const Affine& frame = world.bones[static_cast<size_t>(bone)];
   return radiansToDegrees(std::atan2(frame.c, frame.a));
}

// Children of matched bones take the free child of the parent's match that points most alike.
void matchByHierarchy(const Rig& source, const Rig& target, BoneMapping& mapping)
{
   const WorldPose sourceWorld = solveWorld(source, setupPose(source));
   const WorldPose targetWorld = solveWorld(target, setupPose(target));
   for (size_t t = 0; t < target.bones.size(); ++t)
   {
      const int targetParent = target.bones[t].parent;
      if ((mapping.sourceOf[t] >= 0) || (targetParent < 0) || target.isIkTarget(static_cast<int>(t)))
      {
         continue;
      }
      const int sourceParent = mapping.sourceOf[static_cast<size_t>(targetParent)];
      int best = -1;
      double bestDifference = 0;
      for (size_t s = 0; s < source.bones.size(); ++s)
      {
         const int sourceBone = static_cast<int>(s);
         if ((sourceParent < 0) || (source.bones[s].parent != sourceParent) || source.isIkTarget(sourceBone) ||
             isSourceBoneTaken(mapping, sourceBone))
         {
            continue;
         }
         const double difference =
            std::abs(wrapDegrees(worldDirection(sourceWorld, sourceBone) - worldDirection(targetWorld, static_cast<int>(t))));
         if ((best < 0) || (difference < bestDifference))
         {
            best = sourceBone;
            bestDifference = difference;
         }
      }
      if (best >= 0)
      {
         mapping.sourceOf[t] = best;
         mapping.reasons[t] = BoneMatchReason::Hierarchy;
      }
   }
}

double chainLength(const Rig& rig, const IkConstraintData& ik)
{
   double length = 0;
   for (const int bone : ik.bones)
   {
      length += rig.bones[static_cast<size_t>(bone)].length;
   }
   return length;
}

double ratioOf(double targetLength, double sourceLength)
{
   return ((targetLength > minimumLength) && (sourceLength > minimumLength)) ? (targetLength / sourceLength) : 1.0;
}

// How much longer the target is than the source: by the legs when both have them, else by height.
double bodyRatio(const Rig& source, const Rig& target)
{
   const double sourceLegs = legLength(source);
   const double targetLegs = legLength(target);
   return ratioOf(targetLegs, sourceLegs);
}

// The world frame without its position: how a parent turns and scales a child's move.
Affine linearPart(const Affine& frame)
{
   Affine linear = frame;
   linear.tx = 0;
   linear.ty = 0;
   return linear;
}

// Per target bone: how a source move becomes a target move (parent spaces and proportions).
std::vector<Affine> moveConversions(const Rig& source, const Rig& target, const BoneMapping& mapping)
{
   const WorldPose sourceWorld = solveWorld(source, setupPose(source));
   const WorldPose targetWorld = solveWorld(target, setupPose(target));
   const double body = bodyRatio(source, target);
   std::vector<Affine> conversions(target.bones.size());
   for (size_t t = 0; t < target.bones.size(); ++t)
   {
      const int sourceBone = mapping.sourceOf[t];
      if (sourceBone < 0)
      {
         continue;
      }
      double ratio = body;
      const int targetIk = target.ikConstraintFor(static_cast<int>(t));
      if (target.isIkTarget(static_cast<int>(t)) && source.isIkTarget(sourceBone))
      {
         const double targetChain = chainLength(target, target.ikConstraints[static_cast<size_t>(targetIk)]);
         const double sourceChain = chainLength(source, source.ikConstraints[static_cast<size_t>(source.ikConstraintFor(sourceBone))]);
         ratio = ratioOf(targetChain, sourceChain);
      }
      const int sourceParent = source.bones[static_cast<size_t>(sourceBone)].parent;
      const int targetParent = target.bones[t].parent;
      const Affine fromSource = (sourceParent >= 0) ? linearPart(sourceWorld.bones[static_cast<size_t>(sourceParent)]) : Affine{};
      const Affine toTarget = (targetParent >= 0) ? linearPart(targetWorld.bones[static_cast<size_t>(targetParent)]).inverse() : Affine{};
      Affine scale;
      scale.a = mapping.isMirrored ? -ratio : ratio;  // a mirror image moves the other way across
      scale.d = ratio;
      conversions[t] = toTarget * scale * fromSource;
   }
   return conversions;
}

int slotNamed(const Rig& rig, const Rig& other, int otherSlot)
{
   return rig.findSlot(other.slots[static_cast<size_t>(otherSlot)].name);
}

// Whether `slot` of `rig` has an attachment called `name` in any skin: a picture, a hitbox, a
// clip or a path.
bool hasAttachment(const Rig& rig, int slot, const std::string& name)
{
   const bool isInAnySkin = std::ranges::any_of(
      rig.skins, [&](const Skin& skin) { return (skin.find(slot, name) != nullptr) || (skin.findPath(slot, name) != nullptr); }
   );
   return (rig.findAttachment(slot, name) != nullptr) || (rig.findBoundingBox(slot, name) != nullptr) ||
          (rig.findClipping(slot, name) != nullptr) || (rig.findPath(slot, name) != nullptr) || isInAnySkin;
}

// A draw order of the source in target slots; target slots the source lacks stay where the setup has them.
DrawOrder convertDrawOrder(const Rig& source, const Rig& target, const DrawOrder& order)
{
   DrawOrder converted;
   for (const int slot : order)
   {
      const int targetSlot = slotNamed(target, source, slot);
      if (targetSlot >= 0)
      {
         converted.push_back(targetSlot);
      }
   }
   for (size_t slot = 0; slot < target.slots.size(); ++slot)
   {
      if (std::ranges::find(converted, static_cast<int>(slot)) == converted.end())
      {
         const size_t at = std::min(slot, converted.size());
         converted.insert(converted.begin() + static_cast<std::ptrdiff_t>(at), static_cast<int>(slot));
      }
   }
   return converted;
}

class AnimationTransfer
{
public:
   AnimationTransfer(const Rig& source, const Rig& target, const BoneMapping& mapping, RetargetResult& result)
       : _source(source), _target(target), _mapping(mapping), _result(result), _conversions(moveConversions(source, target, mapping))
   {
   }

   Animation transfer(const Animation& from)
   {
      Animation to;
      to.name = from.name;
      to.frameCount = from.frameCount;
      to.frameMilliseconds = from.frameMilliseconds;
      to.loopMode = from.loopMode;
      to.facesRight = (from.facesRight != _mapping.isMirrored);
      to.cell = from.cell;  // a jump or a kick that needed a larger sprite cell needs it on the target too
      transferBones(from, to);
      transferSlots(from, to);
      transferIk(from, to);
      transferEvents(from, to);
      transferConstraintKeys(from, to);
      return to;
   }

private:
   void note(const Animation& animation, const std::string& what)
   {
      const std::string text = animation.name + ": " + what;
      if (std::ranges::find(_result.notes, text) == _result.notes.end())
      {
         _result.notes.push_back(text);
      }
   }

   int targetBoneOf(int sourceBone) const
   {
      const auto found = std::ranges::find(_mapping.sourceOf, sourceBone);
      return (found != _mapping.sourceOf.end()) ? static_cast<int>(found - _mapping.sourceOf.begin()) : -1;
   }

   void transferBones(const Animation& from, Animation& to)
   {
      for (const auto& [sourceBone, timelines] : from.bones)
      {
         const int targetBone = targetBoneOf(sourceBone);
         if (targetBone < 0)
         {
            note(from, "bone " + _source.bones[static_cast<size_t>(sourceBone)].name + " has no match, its keys were skipped");
            continue;
         }
         BoneTimelines converted = timelines;
         const Affine& conversion = _conversions[static_cast<size_t>(targetBone)];
         for (Key<Vec2>& key : converted.translate)
         {
            key.value = conversion.applyToDirection(key.value);
         }
         if (_mapping.isMirrored)
         {
            // In a mirror image every turn goes the other way.
            for (Key<double>& key : converted.rotate)
            {
               key.value = -key.value;
            }
            for (Key<Vec2>& key : converted.shear)
            {
               key.value = key.value * -1.0;
            }
         }
         to.bones[targetBone] = std::move(converted);
      }
   }

   void transferSlots(const Animation& from, Animation& to)
   {
      for (const auto& [sourceSlot, keys] : from.attachments)
      {
         const int targetSlot = slotNamed(_target, _source, sourceSlot);
         if (targetSlot < 0)
         {
            note(from, "slot " + _source.slots[static_cast<size_t>(sourceSlot)].name + " is missing, its image keys were skipped");
            continue;
         }
         // A key to a picture the target's part lacks would hide the part: it is left out.
         Keys<AttachmentName> shown;
         for (const Key<AttachmentName>& key : keys)
         {
            if (!key.value || hasAttachment(_target, targetSlot, *key.value))
            {
               shown.push_back(key);
            }
            else
            {
               note(
                  from,
                  "part " + _target.slots[static_cast<size_t>(targetSlot)].name + " has no picture " + *key.value +
                     ", its keys to it were skipped"
               );
            }
         }
         if (!shown.empty())
         {
            to.attachments[targetSlot] = std::move(shown);
         }
      }
      for (const auto& [sourceSlot, keys] : from.colors)
      {
         const int targetSlot = slotNamed(_target, _source, sourceSlot);
         if (targetSlot < 0)
         {
            note(from, "slot " + _source.slots[static_cast<size_t>(sourceSlot)].name + " is missing, its colour keys were skipped");
            continue;
         }
         to.colors[targetSlot] = keys;
      }
      for (const auto& [sourceSlot, keys] : from.darkColors)
      {
         if (const int targetSlot = slotNamed(_target, _source, sourceSlot); targetSlot >= 0)
         {
            to.darkColors[targetSlot] = keys;  // a missing slot was noted with its colour keys
         }
      }
      for (const Key<DrawOrder>& key : from.drawOrder)
      {
         Key<DrawOrder> converted = key;
         converted.value = convertDrawOrder(_source, _target, key.value);
         to.drawOrder.push_back(std::move(converted));
      }
   }

   void transferIk(const Animation& from, Animation& to)
   {
      for (const auto& [sourceIk, keys] : from.ik)
      {
         int targetIk = -1;
         for (size_t i = 0; i < _target.ikConstraints.size(); ++i)
         {
            if (matchingIkConstraint(_source, _target, _mapping, static_cast<int>(i)) == sourceIk)
            {
               targetIk = static_cast<int>(i);
            }
         }
         if (targetIk < 0)
         {
            note(from, "IK " + _source.ikConstraints[static_cast<size_t>(sourceIk)].name + " has no match, its keys were skipped");
            continue;
         }
         Keys<IkValue> converted = keys;
         for (Key<IkValue>& key : converted)
         {
            key.value.bendPositive = (key.value.bendPositive != _mapping.isMirrored);
         }
         to.ik[targetIk] = std::move(converted);
      }
      keepSourceBends(from, to);
      followCopiedRotations(to);
   }

   // An arm the source turns bone by bone stands still on a target that pulls the hand to an IK
   // target: nothing moves that IK target. The IK is off in such an animation, so the copied
   // rotations show.
   void followCopiedRotations(Animation& to)
   {
      for (size_t i = 0; i < _target.ikConstraints.size(); ++i)
      {
         const int targetIk = static_cast<int>(i);
         const IkConstraintData& ik = _target.ikConstraints[i];
         const bool isTurned = std::ranges::any_of(
            ik.bones,
            [&to](int bone)
            {
               const auto keys = to.bones.find(bone);
               return (keys != to.bones.end()) && !keys->second.rotate.empty();
            }
         );
         const bool isSourceWithoutIk = (matchingIkConstraint(_source, _target, _mapping, targetIk) < 0);
         if (isSourceWithoutIk && isTurned && !to.bones.contains(ik.target) && !to.ik.contains(targetIk))
         {
            Key<IkValue> off;
            off.value = ik.setup;
            off.value.mix = 0;
            to.ik[targetIk] = {off};
         }
      }
   }

   bool isChainAnimated(const Animation& animation, const IkConstraintData& ik) const
   {
      const auto isAnimated = [&animation](int bone) { return animation.bones.contains(bone); };
      return isAnimated(ik.target) || std::ranges::any_of(ik.bones, isAnimated);
   }

   // Knees and elbows bend the way the motion was made for: a walk on knees that bend backwards
   // falls apart. Moved chains whose bend the animation does not key get the source's setup bend,
   // mirrored with the motion.
   void keepSourceBends(const Animation& from, Animation& to)
   {
      for (size_t i = 0; i < _target.ikConstraints.size(); ++i)
      {
         const int targetIk = static_cast<int>(i);
         const int sourceIk = matchingIkConstraint(_source, _target, _mapping, targetIk);
         const IkConstraintData& target = _target.ikConstraints[i];
         if ((sourceIk < 0) || !target.hasBend() || to.ik.contains(targetIk))
         {
            continue;
         }
         const IkConstraintData& source = _source.ikConstraints[static_cast<size_t>(sourceIk)];
         const bool sourceBend = (source.setup.bendPositive != _mapping.isMirrored);
         if ((sourceBend != target.setup.bendPositive) && isChainAnimated(from, source))
         {
            Key<IkValue> bend;
            bend.value = target.setup;
            bend.value.bendPositive = sourceBend;
            to.ik[targetIk] = {bend};
         }
      }
   }

   // Path and physics keys go to the target's constraint of the same name.
   void transferConstraintKeys(const Animation& from, Animation& to)
   {
      for (const auto& [sourcePath, timelines] : from.paths)
      {
         const std::string& name = _source.pathConstraints[static_cast<size_t>(sourcePath)].name;
         const int targetPath = _target.findPathConstraint(name);
         if (targetPath < 0)
         {
            note(from, "path " + name + " is missing, its keys were skipped");
            continue;
         }
         to.paths[targetPath] = timelines;
      }
      for (const auto& [sourcePhysics, timelines] : from.physics)
      {
         if (sourcePhysics == allPhysicsConstraints)
         {
            to.physics[allPhysicsConstraints] = timelines;
            continue;
         }
         const std::string& name = _source.physicsConstraints[static_cast<size_t>(sourcePhysics)].name;
         const int targetPhysics = _target.findPhysicsConstraint(name);
         if (targetPhysics < 0)
         {
            note(from, "follow-through " + name + " is missing, its keys were skipped");
            continue;
         }
         to.physics[targetPhysics] = timelines;
      }
   }

   void transferEvents(const Animation& from, Animation& to)
   {
      for (const auto& [sourceEvent, keys] : from.events)
      {
         const EventData& event = _source.events[static_cast<size_t>(sourceEvent)];
         int targetEvent = _target.findEvent(event.name);
         if (targetEvent < 0)
         {
            const auto added = std::ranges::find(_result.newEvents, event.name, &EventData::name);
            targetEvent = static_cast<int>(_target.events.size()) + static_cast<int>(added - _result.newEvents.begin());
            if (added == _result.newEvents.end())
            {
               _result.newEvents.push_back(event);
            }
         }
         to.events[targetEvent] = keys;
      }
   }

   const Rig& _source;
   const Rig& _target;
   const BoneMapping& _mapping;
   RetargetResult& _result;
   std::vector<Affine> _conversions;
};
}  // namespace

int BoneMapping::matchedCount() const
{
   return static_cast<int>(std::ranges::count_if(sourceOf, [](int bone) { return bone >= 0; }));
}

void BoneMapping::pick(int targetBone, int sourceBone)
{
   if (sourceBone >= 0)
   {
      std::ranges::replace(sourceOf, sourceBone, -1);
   }
   sourceOf[static_cast<size_t>(targetBone)] = sourceBone;
   reasons[static_cast<size_t>(targetBone)] = (sourceBone >= 0) ? BoneMatchReason::Picked : BoneMatchReason::None;
   for (size_t i = 0; i < sourceOf.size(); ++i)
   {
      if (sourceOf[i] < 0)
      {
         reasons[i] = BoneMatchReason::None;
      }
   }
}

BoneMapping matchBones(const Rig& source, const Rig& target, std::optional<bool> isMirrored)
{
   BoneMapping mapping;
   mapping.sourceOf.assign(target.bones.size(), -1);
   mapping.reasons.assign(target.bones.size(), BoneMatchReason::None);
   mapping.isMirrored = isMirrored.value_or(facesOtherWay(source, target));
   const SwappedSides swapped = swappedSides(source, target, mapping.isMirrored);
   matchByName(source, target, mapping, std::nullopt, swapped);
   matchByName(source, target, mapping, SideReading{}, swapped);
   matchByName(source, target, mapping, frontAsSide(source, target, mapping.isMirrored), {});
   if (!source.bones.empty() && !target.bones.empty() && (mapping.sourceOf[0] < 0) && !isSourceBoneTaken(mapping, 0))
   {
      mapping.sourceOf[0] = 0;  // both roots carry the whole character
      mapping.reasons[0] = BoneMatchReason::Hierarchy;
   }
   matchIkTargets(source, target, mapping);
   matchByPlace(source, target, mapping);
   // Limbs found by hierarchy can complete IK chains and the other way round.
   for (int pass = 0; pass < 2; ++pass)
   {
      matchIkTargets(source, target, mapping);
      matchByHierarchy(source, target, mapping);
   }
   return mapping;
}

double legLength(const Rig& rig)
{
   const WorldPose world = solveWorld(rig, setupPose(rig));
   double total = 0;
   int legs = 0;
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      const bool isBelowHip = ik.hasBend() && (world.origin(ik.target).y < world.origin(ik.bones.front()).y - minimumLength) &&
                              (std::abs(world.origin(ik.target).x - world.origin(ik.bones.front()).x) <
                               std::abs(world.origin(ik.target).y - world.origin(ik.bones.front()).y));
      if (isBelowHip)
      {
         total += chainLength(rig, ik);
         ++legs;
      }
   }
   return (legs > 0) ? (total / legs) : rigHeight(rig);
}

RetargetResult
retargetAnimations(const Rig& source, const std::vector<Animation>& animations, const Rig& target, const BoneMapping& mapping)
{
   RetargetResult result;
   AnimationTransfer transfer(source, target, mapping, result);
   for (const Animation& animation : animations)
   {
      result.animations.push_back(transfer.transfer(animation));
   }
   return result;
}

void applyRetarget(Rig& rig, std::vector<Animation>& animations, RetargetResult result)
{
   for (EventData& event : result.newEvents)
   {
      rig.events.push_back(std::move(event));
   }
   for (Animation& animation : result.animations)
   {
      const auto existing = std::ranges::find(animations, animation.name, &Animation::name);
      if (existing != animations.end())
      {
         animation.cell = existing->cell;  // the replaced animation's sprite cell still fits this character
         *existing = std::move(animation);
      }
      else
      {
         animations.push_back(std::move(animation));
      }
   }
}
