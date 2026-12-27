// Copying animations between characters: bone matching across naming styles, and a walk that
// keeps its feet on the ground and its stride in proportion on a taller character.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>

#include "check.h"
#include "core/physics.h"
#include "core/pose.h"
#include "core/project.h"
#include "core/retarget.h"
#include "io/spine_json.h"
#include "motion/auto_rig.h"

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
   const auto path = testTempRoot() / fileName;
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

   const auto path = testTempRoot() / "retarget_saved.json";
   check(saveSpineJson(tall, path), "the tall character saves");
   const SpineLoadResult reloaded = loadSpineJson(path, {});
   const Animation* savedWalk = reloaded.ok ? findAnimation(reloaded.document.animations, "walk") : nullptr;
   const bool isSame = (savedWalk != nullptr) && (std::abs(
                                                     strideOf(reloaded.document.rig, *savedWalk, tall.rig.findBone("L_Foot_Target")) -
                                                     strideOf(tall.rig, *walk, tall.rig.findBone("L_Foot_Target"))
                                                  ) < footTolerance);
   check(isSame, "the transferred walk survives a save");
}

// The example character's picture as the pose model finds it (canvas pixels, y down), standing
// `stretch` times as tall.
BodyFrame examplePictureJoints(double stretch)
{
   constexpr double ground = 768;
   BodyFrame frame;
   const auto put = [&](Joint joint, double x, double y)
   { frame.joints[static_cast<size_t>(joint)] = {{x, ground - ((ground - y) * stretch)}, 0.9}; };
   put(Joint::HeadTop, 564, 203);
   put(Joint::Neck, 548, 320);
   put(Joint::HipCentre, 558, 547);
   put(Joint::LeftShoulder, 473, 363);
   put(Joint::RightShoulder, 631, 351);
   put(Joint::LeftElbow, 437, 468);
   put(Joint::RightElbow, 657, 450);
   put(Joint::LeftWrist, 415, 543);
   put(Joint::RightWrist, 673, 541);
   put(Joint::LeftHip, 508, 559);
   put(Joint::RightHip, 603, 555);
   put(Joint::LeftKnee, 479, 660);
   put(Joint::RightKnee, 603, 660);
   put(Joint::LeftAnkle, 463, 739);
   put(Joint::RightAnkle, 605, 745);
   return frame;
}

Rig autoRiggedExample(double stretch)
{
   const auto folder = testTempRoot() / "retarget_auto_rig";
   std::filesystem::create_directories(folder);
   Project project = Project::create(folder / "picture.kinetik.json", "picture.json");
   project.settings.layerSource.rootOnCanvas = {576, 768};
   applyProposal(project, *proposeFromJoints(examplePictureJoints(stretch)));
   return project.spine.rig;
}

struct Leg
{
   std::string thigh;
   std::string shin;
};

struct LegPose
{
   Vec2 hip;
   Vec2 knee;
   Vec2 ankle;

   // How far the knee lies left of the line from hip to ankle (negative: right of it).
   double bend() const
   {
      const Vec2 reach = ankle - hip;
      const Vec2 toKnee = knee - hip;
      const double reachLength = lengthOf(reach);
      return (reachLength > 0) ? (((reach.x * toKnee.y) - (reach.y * toKnee.x)) / reachLength) : 0;
   }
};

LegPose legPose(const Rig& rig, const WorldPose& world, const Leg& leg)
{
   const int thigh = rig.findBone(leg.thigh);
   const int shin = rig.findBone(leg.shin);
   return {world.origin(thigh), world.origin(shin), world.tip(shin, rig.bones[static_cast<size_t>(shin)].length)};
}

double worldAngle(const WorldPose& world, int bone)
{
   const Affine& frame = world.bones[static_cast<size_t>(bone)];
   return radiansToDegrees(std::atan2(frame.c, frame.a));
}

// Below this share of a leg's length a foot counts as standing still.
constexpr double stepShare = 0.1;
// How far the copy's head may lean away from the example's.
constexpr double headTolerance = 15;
// Below this share of a leg's length a knee counts as straight: it bends neither way.
constexpr double straightShare = 0.05;
// Below this share of a leg's length above its standing height, the example's foot is on the
// ground. A heel lifting at toe-off is higher and is not a planted foot.
constexpr double plantedShare = 0.01;
// How far above its standing height the copy's planted foot may be, in leg lengths.
constexpr double groundShare = 0.05;

// The example's walk and run on a picture of it that auto-rig rigged: head up, knees bending the
// same way, and each foot stepping with the example's foot on the same side of the picture.
void testAutoRiggedTarget(const Check& check, const Project& example, double stretch)
{
   const Rig& source = example.spine.rig;
   const Rig target = autoRiggedExample(stretch);
   const std::vector<Leg> sourceLegs{{"thigh_front", "shin_front"}, {"thigh_back", "shin_back"}};
   const std::vector<Leg> targetLegs{{"thigh_l", "shin_l"}, {"thigh_r", "shin_r"}};
   std::vector<Animation> moves;
   std::ranges::copy_if(
      example.spine.animations, std::back_inserter(moves), [](const Animation& a) { return (a.name == "walk") || (a.name == "run"); }
   );
   const RetargetResult result = retargetAnimations(source, moves, target, matchBones(source, target));

   const WorldPose sourceSetup = solveWorld(source, setupPose(source));
   const WorldPose targetSetup = solveWorld(target, setupPose(target));
   // The copy's legs by where they stand: each source leg with the target leg standing nearest.
   std::vector<size_t> sameSide;
   for (const Leg& leg : sourceLegs)
   {
      const double x = legPose(source, sourceSetup, leg).ankle.x;
      const auto distance = [&](const Leg& other) { return std::abs(legPose(target, targetSetup, other).ankle.x - x); };
      sameSide.push_back(distance(targetLegs[0]) < distance(targetLegs[1]) ? 0 : 1);
   }
   const double legScale = legLength(source);

   bool isHeadUp = true;
   bool isBendKept = true;
   bool isStepKept = true;
   bool isPlanted = true;
   for (size_t i = 0; i < moves.size(); ++i)
   {
      const Animation& from = moves[i];
      const Animation& to = result.animations[i];
      for (int frame = 0; frame < from.frameCount; ++frame)
      {
         const WorldPose sourceWorld = solveWorld(source, framePose(source, from, frame));
         const WorldPose targetWorld = solveWorld(target, framePose(target, to, frame));
         const double lean =
            wrapDegrees(worldAngle(targetWorld, target.findBone("head")) - worldAngle(sourceWorld, source.findBone("head")));
         isHeadUp = isHeadUp && (std::abs(lean) < headTolerance);
         for (size_t leg = 0; leg < sourceLegs.size(); ++leg)
         {
            const Leg& targetLeg = targetLegs[sameSide[leg]];
            const LegPose sourcePose = legPose(source, sourceWorld, sourceLegs[leg]);
            const LegPose targetPose = legPose(target, targetWorld, targetLeg);
            const bool isBent = (std::abs(sourcePose.bend()) > straightShare * legScale) &&
                                (std::abs(targetPose.bend()) > straightShare * legLength(target));
            isBendKept = isBendKept && (!isBent || ((sourcePose.bend() > 0) == (targetPose.bend() > 0)));
            const Vec2 sourceStep = sourcePose.ankle - legPose(source, sourceSetup, sourceLegs[leg]).ankle;
            const Vec2 targetStep = targetPose.ankle - legPose(target, targetSetup, targetLeg).ankle;
            if (std::abs(sourceStep.x) > stepShare * legScale)
            {
               isStepKept = isStepKept && ((sourceStep.x > 0) == (targetStep.x > 0));
            }
            if (std::abs(sourceStep.y) < plantedShare * legScale)
            {
               isPlanted = isPlanted && (std::abs(targetStep.y) < groundShare * legLength(target));
            }
         }
      }
   }
   const std::string character = (stretch == 1) ? "a picture of the example" : "a stretched picture of the example";
   check(isHeadUp, character + " keeps its head up in the example's walk and run");
   check(isBendKept, character + " bends its knees the way the example does");
   check(isStepKept, character + " steps each foot with the example's foot on the same side of the picture");
   check(isPlanted, character + " keeps a foot on the ground where the example does");
}
// --- mirrored and differently named rigs -------------------------------------------------------

// A side-view walker's bones by what they are, so rigs with other names and sides compare. The
// "near" leg is drawn in front, on the side the walker faces.
using WalkerNames = std::map<std::string, std::string>;

const WalkerNames walkerNames{
   {"root", "root"},
   {"hips", "hips"},
   {"torso", "torso"},
   {"head", "head"},
   {"nearThigh", "thigh_L"},
   {"nearShin", "shin_L"},
   {"nearFoot", "foot_L"},
   {"nearIk", "ik_foot_L"},
   {"nearLeg", "leg_L"},
   {"farThigh", "thigh_R"},
   {"farShin", "shin_R"},
   {"farFoot", "foot_R"},
   {"farIk", "ik_foot_R"},
   {"farLeg", "leg_R"},
};

// The same walker naming its left the right: the near leg is called right.
const WalkerNames swappedNames{
   {"root", "root"},
   {"hips", "hips"},
   {"torso", "torso"},
   {"head", "head"},
   {"nearThigh", "thigh_R"},
   {"nearShin", "shin_R"},
   {"nearFoot", "foot_R"},
   {"nearIk", "ik_foot_R"},
   {"nearLeg", "leg_R"},
   {"farThigh", "thigh_L"},
   {"farShin", "shin_L"},
   {"farFoot", "foot_L"},
   {"farIk", "ik_foot_L"},
   {"farLeg", "leg_L"},
};

// Names that say nothing about sides, and little about body parts.
const WalkerNames otherNames{
   {"root", "origin"},
   {"hips", "base"},
   {"torso", "mid"},
   {"head", "top"},
   {"nearThigh", "leg_upper_1"},
   {"nearShin", "leg_lower_1"},
   {"nearFoot", "toe_1"},
   {"nearIk", "goal_1"},
   {"nearLeg", "chain_1"},
   {"farThigh", "leg_upper_2"},
   {"farShin", "leg_lower_2"},
   {"farFoot", "toe_2"},
   {"farIk", "goal_2"},
   {"farLeg", "chain_2"},
};

std::string number(double value)
{
   return std::to_string(value);
}

// A walker facing right (`facing` 1) or left (-1), `scale` times the size, with IK legs whose knees
// bend forwards. With `isFarLegFirst`, the far leg's bones come first in the skeleton.
std::string walkerJson(const WalkerNames& names, double facing, double scale, bool isFarLegFirst)
{
   const auto name = [&](const std::string& role) { return "\"" + names.at(role) + "\""; };
   const auto leg = [&](const std::string& side, double x)
   {
      return R"({"name": )" + name(side + "Thigh") + R"(, "parent": )" + name("hips") + R"(, "x": )" + number(x * scale) +
             R"(, "rotation": -90, "length": )" + number(50 * scale) + "},\n" + R"({"name": )" + name(side + "Shin") + R"(, "parent": )" +
             name(side + "Thigh") + R"(, "x": )" + number(50 * scale) + R"(, "length": )" + number(45 * scale) + "},\n" + R"({"name": )" +
             name(side + "Foot") + R"(, "parent": )" + name(side + "Shin") + R"(, "x": )" + number(45 * scale) + R"(, "rotation": )" +
             number(90 * facing) + R"(, "length": )" + number(15 * scale) + "},\n";
   };
   const auto ikBone = [&](const std::string& side, double x)
   {
      return R"({"name": )" + name(side + "Ik") + R"(, "parent": )" + name("root") + R"(, "x": )" + number(x * scale) + R"(, "y": )" +
             number(10 * scale) + "}";
   };
   const auto ik = [&](const std::string& side)
   {
      return R"({"name": )" + name(side + "Leg") + R"(, "bones": [)" + name(side + "Thigh") + ", " + name(side + "Shin") +
             R"(], "target": )" + name(side + "Ik") + R"(, "bendPositive": )" + ((facing > 0) ? "true" : "false") + "}";
   };
   const auto slot = [&](const std::string& role) { return R"({"name": )" + name(role) + R"(, "bone": )" + name(role) + "}"; };
   const double near = 6 * facing;
   const std::string legs = isFarLegFirst ? (leg("far", -near) + leg("near", near)) : (leg("near", near) + leg("far", -near));
   return R"({"skeleton": {"spine": "4.1.00", "fps": 30}, "bones": [
      {"name": )" +
          name("root") + "},\n" + R"({"name": )" + name("hips") + R"(, "parent": )" + name("root") + R"(, "y": )" + number(100 * scale) +
          "},\n" + R"({"name": )" + name("torso") + R"(, "parent": )" + name("hips") + R"(, "rotation": 90, "length": )" +
          number(60 * scale) + "},\n" + R"({"name": )" + name("head") + R"(, "parent": )" + name("torso") + R"(, "x": )" +
          number(60 * scale) + R"(, "rotation": )" + number(-15 * facing) + R"(, "length": )" + number(20 * scale) + "},\n" + legs +
          ikBone("near", near) + ",\n" + ikBone("far", -near) + "],\n" + R"("slots": [)" + slot("farThigh") + ", " + slot("farShin") +
          ", " + slot("farFoot") + ", " + slot("torso") + ", " + slot("head") + ", " + slot("nearThigh") + ", " + slot("nearShin") + ", " +
          slot("nearFoot") + "],\n" + R"("ik": [)" + ik("near") + ", " + ik("far") + "]}";
}

// The walker's walk: feet stepping by IK, hips swaying forwards, torso, head and a toe turning,
// and the far knee's bend keyed.
const char* walkerWalk = R"("animations": {"walk": {
   "bones": {
      "ik_foot_L": {"translate": [{"x": -20}, {"time": 0.2, "x": 20}, {"time": 0.3, "y": 15}, {"time": 0.4, "x": -20}]},
      "ik_foot_R": {"translate": [{"x": 20}, {"time": 0.1, "y": 15}, {"time": 0.2, "x": -20}, {"time": 0.4, "x": 20}]},
      "hips": {"translate": [{}, {"time": 0.2, "x": 10, "y": -4}, {"time": 0.4}]},
      "torso": {"rotate": [{}, {"time": 0.2, "value": -8}, {"time": 0.4}]},
      "head": {"rotate": [{"value": 5}, {"time": 0.2, "value": -5}, {"time": 0.4, "value": 5}]},
      "foot_L": {"rotate": [{}, {"time": 0.2, "value": 20}, {"time": 0.4}]}
   },
   "ik": {"leg_R": [{"mix": 1, "bendPositive": true}]}
}})";

SpineDocument loadWalker(const WalkerNames& names, double facing, double scale, bool isFarLegFirst, const std::string& fileName)
{
   std::string json = walkerJson(names, facing, scale, isFarLegFirst);
   if (&names == &walkerNames)
   {
      json.back() = ',';
      json += walkerWalk;
      json += "}";
   }
   return loadCharacter(json.c_str(), fileName);
}

// Whether `target` playing `copy` looks like `source` playing `walk`, `scale` times as large and
// mirrored (`mirror` -1) or not (1): every part in the same place on every frame.
bool playsAlike(
   const SpineDocument& source,
   const WalkerNames& targetNames,
   const SpineDocument& target,
   const Animation& copy,
   double mirror,
   double scale
)
{
   constexpr double placeTolerance = 0.5;
   const Animation& walk = source.animations.front();
   bool isAlike = walk.frameCount == copy.frameCount;
   for (int frame = 0; isAlike && (frame < walk.frameCount); ++frame)
   {
      const WorldPose from = solveWorld(source.rig, samplePose(source.rig, walk, frame));
      const WorldPose to = solveWorld(target.rig, samplePose(target.rig, copy, frame));
      for (const auto& [role, sourceName] : walkerNames)
      {
         const int sourceBone = source.rig.findBone(sourceName);
         const int targetBone = target.rig.findBone(targetNames.at(role));
         if ((sourceBone < 0) || (targetBone < 0))
         {
            continue;  // IK constraint names
         }
         const auto expected = [&](Vec2 point) { return Vec2{point.x * mirror, point.y} * scale; };
         const Vec2 sourceTip = from.tip(sourceBone, source.rig.bones[static_cast<size_t>(sourceBone)].length);
         const Vec2 targetTip = to.tip(targetBone, target.rig.bones[static_cast<size_t>(targetBone)].length);
         isAlike = isAlike && (lengthOf(to.origin(targetBone) - expected(from.origin(sourceBone))) < placeTolerance) &&
                   (lengthOf(targetTip - expected(sourceTip)) < placeTolerance);
      }
   }
   return isAlike;
}

// Whether every bone of the target copies the source bone of the same role.
bool matchesByRole(const Rig& source, const Rig& target, const WalkerNames& targetNames, const BoneMapping& mapping)
{
   return std::ranges::all_of(
      walkerNames,
      [&](const auto& role)
      {
         const int targetBone = target.findBone(targetNames.at(role.first));
         return (targetBone < 0) || (mapping.sourceOf[static_cast<size_t>(targetBone)] == source.findBone(role.second));
      }
   );
}

// A walk copied onto `target` looks like the source's walk without any fixing by hand.
void testWalkerCopy(
   const Check& check,
   const SpineDocument& source,
   const WalkerNames& names,
   const SpineDocument& target,
   double mirror,
   double scale,
   const std::string& character
)
{
   const BoneMapping mapping = matchBones(source.rig, target.rig);
   check(
      mapping.isMirrored == (mirror < 0), character + (mirror < 0 ? " is seen as facing the other way" : " is seen as facing the same way")
   );
   check(matchesByRole(source.rig, target.rig, names, mapping), character + ": each leg copies the leg drawn in its place");
   const RetargetResult result = retargetAnimations(source.rig, source.animations, target.rig, mapping);
   check(result.notes.empty() && (result.animations.size() == 1), character + ": the whole walk comes along");
   if (result.animations.size() != 1)
   {
      return;
   }
   check(
      playsAlike(source, names, target, result.animations.front(), mirror, scale),
      character + (mirror < 0 ? ": the walk plays as its mirror image" : ": the walk plays the same")
   );
   check(
      result.animations.front().facesRight == (mirror > 0),
      character + (mirror < 0 ? ": the copy faces the other way" : ": the copy faces the same way")
   );
}

void testMirroredAndRenamedRigs(const Check& check)
{
   const SpineDocument source = loadWalker(walkerNames, 1, 1, false, "retarget_walker.json");
   const SpineDocument mirrored = loadWalker(walkerNames, -1, 1, false, "retarget_walker_mirrored.json");
   const SpineDocument swapped = loadWalker(swappedNames, 1, 1, false, "retarget_walker_swapped.json");
   const SpineDocument renamed = loadWalker(otherNames, -1, 1.3, true, "retarget_walker_renamed.json");
   check(
      (source.animations.size() == 1) && !mirrored.rig.bones.empty() && !swapped.rig.bones.empty() && !renamed.rig.bones.empty(),
      "the walkers load"
   );
   if (source.animations.size() != 1)
   {
      return;
   }
   testWalkerCopy(check, source, walkerNames, mirrored, -1, 1, "a walker facing the other way");
   testWalkerCopy(check, source, swappedNames, swapped, 1, 1, "a walker naming its left the right");
   testWalkerCopy(check, source, otherNames, renamed, -1, 1.3, "a larger walker of other bone names facing the other way");

   const BoneMapping forced = matchBones(source.rig, mirrored.rig, false);
   check(!forced.isMirrored, "the artist can turn mirroring off");
}
}  // namespace

// A picture key to a picture the target's part does not have is left out, with a note: it would
// hide the part. Hiding the part and showing a picture it has are copied.
void testMissingPictureKeys(const Check& check, const SpineDocument& source, Rig target)
{
   const int sourceSlot = source.rig.findSlot("torso");
   const int targetSlot = target.findSlot("torso");
   RegionAttachment torso;
   torso.name = "torso";
   target.slots[static_cast<size_t>(targetSlot)].attachments.push_back(torso);
   Animation walk = source.animations.front();
   walk.attachments[sourceSlot] = {
      {.frame = 0, .value = std::string("torso_side")}, {.frame = 2, .value = std::nullopt}, {.frame = 4, .value = std::string("torso")}
   };
   const RetargetResult result = retargetAnimations(source.rig, {walk}, target, matchBones(source.rig, target));
   const auto copied = result.animations.front().attachments.find(targetSlot);
   check(
      (copied != result.animations.front().attachments.end()) && (copied->second.size() == 2) && (copied->second[0].frame == 2) &&
         (copied->second[1].value == std::string("torso")),
      "only the picture keys the target's part can show are copied"
   );
   check(
      std::ranges::any_of(result.notes, [](const std::string& note) { return note.find("no picture torso_side") != std::string::npos; }),
      "a skipped picture key is noted"
   );
}

// The storm mage's arms are turned bone by bone, the ninja's hands follow IK targets: the copied
// walk still swings her arms.
void testArmsWithoutIkInTheSource(const Check& check)
{
   const std::filesystem::path examples(EXAMPLES_FOLDER);
   const auto mage = Project::open(examples / "storm_mage" / "spine" / "storm_mage.kinetik.json");
   const auto ninja = Project::open(examples / "ninja" / "spine" / "ninja.kinetik.json");
   check(mage && ninja, "the storm mage and the ninja open");
   if (!mage || !ninja)
   {
      return;
   }
   const Rig& rig = ninja->spine.rig;
   const RetargetResult result = retargetAnimations(mage->spine.rig, mage->spine.animations, rig, matchBones(mage->spine.rig, rig));
   const Animation* walk = findAnimation(result.animations, "walk");
   check(walk != nullptr, "the ninja gets the storm mage's walk");
   if (walk == nullptr)
   {
      return;
   }
   for (const char* arm : {"upperarm_front", "upperarm_back"})
   {
      double lowest = 360;
      double highest = -360;
      for (int frame = 0; frame < walk->frameCount; ++frame)
      {
         const double angle = worldAngle(solveWorld(rig, samplePose(rig, *walk, frame)), rig.findBone(arm));
         lowest = std::min(lowest, angle);
         highest = std::max(highest, angle);
      }
      check(highest - lowest > 5, std::string("the copied walk swings ") + arm + " (by " + number(highest - lowest) + " degrees)");
   }
}

void testRetarget(const Check& check)
{
   testArmsWithoutIkInTheSource(check);
   const SpineDocument shortDocument = loadCharacter(shortCharacter, "retarget_short.json");
   const SpineDocument tallDocument = loadCharacter(tallCharacter, "retarget_tall.json");
   check(!shortDocument.rig.bones.empty() && !tallDocument.rig.bones.empty(), "both test characters load");
   if (shortDocument.rig.bones.empty() || tallDocument.rig.bones.empty())
   {
      return;
   }
   testMatching(check, shortDocument.rig, tallDocument.rig);
   testWalkTransfer(check, shortDocument, tallDocument);
   testMirroredAndRenamedRigs(check);
   testMissingPictureKeys(check, shortDocument, tallDocument.rig);
   const auto example = Project::open(EXAMPLE_PROJECT_FILE);
   check(example.has_value(), "the example character opens");
   if (example)
   {
      for (const double stretch : {1.0, 1.3})
      {
         testAutoRiggedTarget(check, *example, stretch);
      }
   }

   Animation jump = shortDocument.animations.front();
   jump.cell = CellLayout{};
   const RetargetResult jumpResult =
      retargetAnimations(shortDocument.rig, {jump}, tallDocument.rig, matchBones(shortDocument.rig, tallDocument.rig));
   check(jumpResult.animations.front().cell.has_value(), "an animation with its own sprite cell keeps it on the target");
}
