// Copying animations between characters: bone matching across naming styles, and a walk that
// keeps its feet on the ground and its stride in proportion on a taller character.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/pose.h"
#include "core/retarget.h"
#include "io/spine_json.h"

namespace
{
// A short character, side view: legs of 50 + 50, named front and back, with a tail.
const char* shortCharacter = R"({
   "skeleton": {"spine": "4.1.00", "fps": 30},
   "bones": [
      {"name": "root"},
      {"name": "pelvis", "parent": "root", "y": 90, "rotation": 90},
      {"name": "torso", "parent": "pelvis", "rotation": 0, "length": 60},
      {"name": "tail", "parent": "pelvis", "rotation": 180, "length": 40},
      {"name": "thigh_front", "parent": "pelvis", "rotation": 180, "length": 50},
      {"name": "shin_front", "parent": "thigh_front", "x": 50, "length": 50},
      {"name": "thigh_back", "parent": "pelvis", "rotation": 180, "length": 50},
      {"name": "shin_back", "parent": "thigh_back", "x": 50, "length": 50},
      {"name": "ik_foot_front", "parent": "root"},
      {"name": "ik_foot_back", "parent": "root"}
   ],
   "slots": [{"name": "tail", "bone": "tail"}, {"name": "torso", "bone": "torso"}],
   "ik": [{"name": "leg_front", "bones": ["thigh_front", "shin_front"], "target": "ik_foot_front"},
          {"name": "leg_back", "bones": ["thigh_back", "shin_back"], "target": "ik_foot_back", "order": 1}],
   "events": {"step": {}},
   "animations": {"walk": {
      "bones": {
         "ik_foot_front": {"translate": [{"x": -30}, {"time": 0.2, "x": 30}, {"time": 0.3, "y": 20}, {"time": 0.4, "x": -30}]},
         "ik_foot_back": {"translate": [{"x": 30}, {"time": 0.1, "y": 20}, {"time": 0.2, "x": -30}, {"time": 0.4, "x": 30}]},
         "pelvis": {"translate": [{}, {"time": 0.1, "y": -5}, {"time": 0.2}, {"time": 0.3, "y": -5}, {"time": 0.4}]},
         "torso": {"rotate": [{}, {"time": 0.2, "value": 10}, {"time": 0.4}]},
         "tail": {"rotate": [{}, {"time": 0.2, "value": 20}, {"time": 0.4}]}
      },
      "slots": {"tail": {"rgba": [{"color": "ffffffff"}]}},
      "events": [{"time": 0.2, "name": "step"}]
   }}
})";

// A tall character, front-view naming: legs of 80 + 80, a hip bone turned the other way, and a cape.
const char* tallCharacter = R"({
   "skeleton": {"spine": "4.1.00", "fps": 30},
   "bones": [
      {"name": "root"},
      {"name": "Hips", "parent": "root", "y": 144},
      {"name": "Chest", "parent": "Hips", "rotation": 90, "length": 90},
      {"name": "Cape", "parent": "Chest", "rotation": 170, "length": 70},
      {"name": "L_UpperLeg", "parent": "Hips", "rotation": -90, "length": 80},
      {"name": "L_LowerLeg", "parent": "L_UpperLeg", "x": 80, "length": 80},
      {"name": "R_UpperLeg", "parent": "Hips", "rotation": -90, "length": 80},
      {"name": "R_LowerLeg", "parent": "R_UpperLeg", "x": 80, "length": 80},
      {"name": "L_Foot_Target", "parent": "root"},
      {"name": "R_Foot_Target", "parent": "root"}
   ],
   "slots": [{"name": "torso", "bone": "Chest"}, {"name": "cape", "bone": "Cape"}],
   "ik": [{"name": "LeftLeg", "bones": ["L_UpperLeg", "L_LowerLeg"], "target": "L_Foot_Target"},
          {"name": "RightLeg", "bones": ["R_UpperLeg", "R_LowerLeg"], "target": "R_Foot_Target", "order": 1}]
})";

constexpr double footTolerance = 0.5;
constexpr double ratioTolerance = 0.01;
constexpr double angleTolerance = 0.01;

SpineDocument loadCharacter(const char* json, const std::string& fileName)
{
   const auto path = std::filesystem::temp_directory_path() / fileName;
   std::ofstream(path) << json;
   return loadSpineJson(path, {}).document;
}

const Animation* findAnimation(const std::vector<Animation>& animations, const std::string& name)
{
   const auto found = std::ranges::find(animations, name, &Animation::name);
   return (found != animations.end()) ? &*found : nullptr;
}

double footY(const Rig& rig, const Animation& walk, int frame, int shin)
{
   const WorldPose world = solveWorld(rig, samplePose(rig, walk, frame));
   return world.tip(shin, rig.bones[static_cast<size_t>(shin)].length).y;
}

// How far the foot target travels forwards and back over the walk.
double strideOf(const Rig& rig, const Animation& walk, int target)
{
   double low = 0;
   double high = 0;
   for (int frame = 0; frame < walk.frameCount; ++frame)
   {
      const double x = solveWorld(rig, samplePose(rig, walk, frame)).origin(target).x;
      low = std::min(low, x);
      high = std::max(high, x);
   }
   return high - low;
}

void testMatching(const Check& check, const Rig& shortRig, const Rig& tallRig)
{
   const BoneMapping mapping = matchBones(shortRig, tallRig);
   const auto sourceName = [&](const std::string& target)
   {
      const int source = mapping.sourceOf[static_cast<size_t>(tallRig.findBone(target))];
      return (source >= 0) ? shortRig.bones[static_cast<size_t>(source)].name : std::string("-");
   };
   check(sourceName("L_UpperLeg") == "thigh_front", "L_UpperLeg matches thigh_front (left is front, upper leg is thigh)");
   check(sourceName("R_LowerLeg") == "shin_back", "R_LowerLeg matches shin_back (lower leg is shin)");
   check(sourceName("Hips") == "pelvis", "Hips matches pelvis");
   check(sourceName("Chest") == "torso", "Chest matches torso");
   check(sourceName("L_Foot_Target") == "ik_foot_front", "foot targets match across naming styles");
   check(sourceName("Cape") == "-", "a bone the source lacks stays unmatched");

   BoneMapping fixed = mapping;
   fixed.pick(tallRig.findBone("Cape"), shortRig.findBone("tail"));
   check(fixed.reasons[static_cast<size_t>(tallRig.findBone("Cape"))] == BoneMatchReason::Picked, "a bone can be matched by hand");
}

void testWalkTransfer(const Check& check, const SpineDocument& shortCharacterDocument, SpineDocument tall)
{
   const Rig& shortRig = shortCharacterDocument.rig;
   const BoneMapping mapping = matchBones(shortRig, tall.rig);
   RetargetResult result = retargetAnimations(shortRig, shortCharacterDocument.animations, tall.rig, mapping);
   check(result.animations.size() == 1, "the walk is transferred");
   const auto mentions = [&](const std::string& word)
   { return std::ranges::any_of(result.notes, [&](const std::string& note) { return note.find(word) != std::string::npos; }); };
   check(mentions("tail"), "the tail the tall character lacks is skipped with a note");
   Animation ownWalk;
   ownWalk.name = "walk";
   ownWalk.cell = CellLayout{};
   tall.animations.push_back(ownWalk);
   applyRetarget(tall.rig, tall.animations, std::move(result));
   check(tall.animations.size() == 1, "the walk replaces the character's own walk");
   check(tall.animations.front().cell.has_value(), "the replaced walk keeps its own sprite cell");
   const Animation* walk = findAnimation(tall.animations, "walk");
   const Animation* original = findAnimation(shortCharacterDocument.animations, "walk");
   if ((walk == nullptr) || (original == nullptr))
   {
      check(false, "the tall character has a walk");
      return;
   }
   check(!walk->bones.contains(tall.rig.findBone("Cape")), "the cape keeps its setup pose");
   check(walk->events.size() == 1 && (tall.rig.findEvent("step") >= 0), "the footstep event comes along");

   const int sourceShin = shortRig.findBone("shin_front");
   const int targetShin = tall.rig.findBone("L_LowerLeg");
   bool isPlanted = true;
   for (int frame = 0; frame < walk->frameCount; ++frame)
   {
      const bool isContact = std::abs(footY(shortRig, *original, frame, sourceShin)) < footTolerance;
      if (isContact)
      {
         isPlanted = isPlanted && (std::abs(footY(tall.rig, *walk, frame, targetShin)) < footTolerance);
      }
   }
   check(isPlanted, "the tall character's foot is on the ground on every contact frame");

   const double legRatio = legLength(tall.rig) / legLength(shortRig);
   const double strideRatio =
      strideOf(tall.rig, *walk, tall.rig.findBone("L_Foot_Target")) / strideOf(shortRig, *original, shortRig.findBone("ik_foot_front"));
   check(std::abs(legRatio - 1.6) < ratioTolerance, "leg lengths are measured from the IK legs");
   check(std::abs(strideRatio - legRatio) < ratioTolerance, "the stride grows with the leg length");

   const int middle = walk->frameCount / 2;
   const double sourceBob = samplePose(shortRig, *original, middle).bones[static_cast<size_t>(shortRig.findBone("pelvis"))].position.y - 90;
   const double targetBob = samplePose(tall.rig, *walk, middle).bones[static_cast<size_t>(tall.rig.findBone("Hips"))].position.y - 144;
   check(std::abs(targetBob - sourceBob * legRatio) < ratioTolerance, "the hips bob scales with the leg length");

   bool isAngleKept = true;
   for (int frame = 0; frame < walk->frameCount; ++frame)
   {
      const double source = samplePose(shortRig, *original, frame).bones[static_cast<size_t>(shortRig.findBone("torso"))].rotation;
      const double target = samplePose(tall.rig, *walk, frame).bones[static_cast<size_t>(tall.rig.findBone("Chest"))].rotation - 90;
      isAngleKept = isAngleKept && (std::abs(source - target) < angleTolerance);
   }
   check(isAngleKept, "the torso turns by the same angles on the tall character");

   const auto path = std::filesystem::temp_directory_path() / "retarget_saved.json";
   check(saveSpineJson(tall, path), "the tall character saves");
   const SpineLoadResult reloaded = loadSpineJson(path, {});
   const Animation* savedWalk = reloaded.ok ? findAnimation(reloaded.document.animations, "walk") : nullptr;
   const bool isSame = (savedWalk != nullptr) && (std::abs(
                                                     strideOf(reloaded.document.rig, *savedWalk, tall.rig.findBone("L_Foot_Target")) -
                                                     strideOf(tall.rig, *walk, tall.rig.findBone("L_Foot_Target"))
                                                  ) < footTolerance);
   check(isSame, "the transferred walk survives a save");
}
}  // namespace

void testRetarget(const Check& check)
{
   const SpineDocument shortDocument = loadCharacter(shortCharacter, "retarget_short.json");
   const SpineDocument tallDocument = loadCharacter(tallCharacter, "retarget_tall.json");
   check(!shortDocument.rig.bones.empty() && !tallDocument.rig.bones.empty(), "both test characters load");
   if (shortDocument.rig.bones.empty() || tallDocument.rig.bones.empty())
   {
      return;
   }
   testMatching(check, shortDocument.rig, tallDocument.rig);
   testWalkTransfer(check, shortDocument, tallDocument);

   Animation jump = shortDocument.animations.front();
   jump.cell = CellLayout{};
   const RetargetResult jumpResult =
      retargetAnimations(shortDocument.rig, {jump}, tallDocument.rig, matchBones(shortDocument.rig, tallDocument.rig));
   check(jumpResult.animations.front().cell.has_value(), "an animation with its own sprite cell keeps it on the target");
}
