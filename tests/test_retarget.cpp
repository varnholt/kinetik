// Copying animations between characters: bone matching across naming styles, and a walk that
// keeps its feet on the ground and its stride in proportion on a taller character.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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
   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "retarget_auto_rig";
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
