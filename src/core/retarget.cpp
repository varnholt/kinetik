#include "core/retarget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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

enum class SideSpelling
{
   AsWritten,
   FrontIsLeft  // side views name limbs front and back, front views left and right
};

// A bone name reduced to its meaning: sorted words with one spelling for each side and body part.
std::string canonicalName(const std::string& name, SideSpelling sides)
{
   std::vector<std::string> words;
   for (const std::string& word : joinLimbWords(nameWords(name)))
   {
      const auto synonym = wordSynonyms().find(word);
      std::string meaning = (synonym != wordSynonyms().end()) ? synonym->second : word;
      if (sides == SideSpelling::FrontIsLeft)
      {
         meaning = (meaning == "front") ? "left" : (meaning == "back") ? "right" : meaning;
      }
      words.push_back(meaning);
   }
   std::ranges::sort(words);
   std::string canonical;
   for (const std::string& word : words)
   {
      canonical += word + " ";
   }
   return canonical;
}

bool isSourceBoneTaken(const BoneMapping& mapping, int sourceBone)
{
   return std::ranges::find(mapping.sourceOf, sourceBone) != mapping.sourceOf.end();
}

void matchByName(const Rig& source, const Rig& target, BoneMapping& mapping, std::optional<SideSpelling> sides)
{
   for (size_t t = 0; t < target.bones.size(); ++t)
   {
      if (mapping.sourceOf[t] >= 0)
      {
         continue;
      }
      for (size_t s = 0; s < source.bones.size(); ++s)
      {
         const int sourceBone = static_cast<int>(s);
         const bool isSame = sides ? (canonicalName(source.bones[s].name, *sides) == canonicalName(target.bones[t].name, *sides))
                                   : (source.bones[s].name == target.bones[t].name);
         if (isSame && !isSourceBoneTaken(mapping, sourceBone))
         {
            mapping.sourceOf[t] = sourceBone;
            mapping.reasons[t] = sides ? BoneMatchReason::SimilarName : BoneMatchReason::Name;
            break;
         }
      }
   }
}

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
      scale.a = ratio;
      scale.d = ratio;
      conversions[t] = toTarget * scale * fromSource;
   }
   return conversions;
}

int slotNamed(const Rig& rig, const Rig& other, int otherSlot)
{
   return rig.findSlot(other.slots[static_cast<size_t>(otherSlot)].name);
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
      to.facesRight = from.facesRight;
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
         to.attachments[targetSlot] = keys;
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
         to.ik[targetIk] = keys;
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

BoneMapping matchBones(const Rig& source, const Rig& target)
{
   BoneMapping mapping;
   mapping.sourceOf.assign(target.bones.size(), -1);
   mapping.reasons.assign(target.bones.size(), BoneMatchReason::None);
   matchByName(source, target, mapping, std::nullopt);
   matchByName(source, target, mapping, SideSpelling::AsWritten);
   matchByName(source, target, mapping, SideSpelling::FrontIsLeft);
   if (!source.bones.empty() && !target.bones.empty() && (mapping.sourceOf[0] < 0) && !isSourceBoneTaken(mapping, 0))
   {
      mapping.sourceOf[0] = 0;  // both roots carry the whole character
      mapping.reasons[0] = BoneMatchReason::Hierarchy;
   }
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
