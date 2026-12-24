// Tests for finger tracking in motion from video: where the hand model looks, which bones the
// fingers find, and how finger bones follow a track.

#include <algorithm>
#include <cmath>
#include <string>

#include "check.h"
#include "core/pose.h"
#include "motion/body_mapping.h"
#include "motion/hand_crop.h"
#include "motion/motion_retarget.h"
#include "motion/pose_detector.h"

namespace
{
constexpr double tracked = 0.9;
constexpr double angleTolerance = 1.0;

struct Arm
{
   Rig rig;
   int hand = 0;
   int index = 0;
   int indexMiddle = 0;
   int indexEnd = 0;
   int thumb = 0;
};

// A left arm hanging down, with a hand, a three-bone index finger and a thumb without a side.
Arm makeArm()
{
   Arm arm;
   Rig& rig = arm.rig;
   auto add = [&](const char* name, int parent, Vec2 position, double rotation, double length)
   {
      rig.bones.push_back({name, parent, position, rotation, {1, 1}, length, ""});
      return static_cast<int>(rig.bones.size()) - 1;
   };
   add("root", -1, {}, 0, 0);
   const int upperArm = add("upper_arm_L", 0, {0, 100}, -90, 50);
   const int forearm = add("forearm_L", upperArm, {50, 0}, 0, 50);
   arm.hand = add("hand_L", forearm, {50, 0}, 0, 20);
   arm.index = add("index_L", arm.hand, {20, 0}, 0, 10);
   arm.indexMiddle = add("index_L_2", arm.index, {10, 0}, 0, 8);
   arm.indexEnd = add("index_L_3", arm.indexMiddle, {8, 0}, 0, 6);
   arm.thumb = add("thumb", arm.hand, {5, 0}, 30, 10);
   add("spine_middle", 0, {}, 90, 40);
   return arm;
}

void set(BodyFrame& body, Joint joint, Vec2 position)
{
   body[joint] = {position, tracked};
}

// The arm hangs straight down in the video. The hand points down, or right when `isBent`; the
// index finger's middle segment then points right too.
BodyFrame armFrame(bool isBent)
{
   BodyFrame body;
   const Vec2 wrist{300, 200};
   set(body, Joint::LeftShoulder, {300, 100});
   set(body, Joint::LeftElbow, {300, 150});
   set(body, Joint::LeftWrist, wrist);
   set(body, fingerJoint(Hand::Left, Finger::Middle, 0), wrist + (isBent ? Vec2{20, 0} : Vec2{0, 20}));
   const Vec2 knuckle = wrist + Vec2{-3, 20};
   const Vec2 second = knuckle + Vec2{0, 10};
   const Vec2 third = second + (isBent ? Vec2{8, 0} : Vec2{0, 8});
   set(body, fingerJoint(Hand::Left, Finger::Index, 0), knuckle);
   set(body, fingerJoint(Hand::Left, Finger::Index, 1), second);
   set(body, fingerJoint(Hand::Left, Finger::Index, 2), third);
   set(body, fingerJoint(Hand::Left, Finger::Index, 3), third + Vec2{6, 0});
   return body;
}

double worldDegrees(const Rig& rig, const Pose& pose, int bone)
{
   return directionDegrees(solveWorld(rig, pose).bones[bone].applyToDirection({1, 0}));
}

bool nearDegrees(double a, double b)
{
   return std::abs(wrapDegrees(a - b)) <= angleTolerance;
}

void testHandCrop(const Check& check)
{
   BodyFrame body;
   set(body, Joint::LeftElbow, {100, 100});
   set(body, Joint::LeftWrist, {100, 200});
   const auto crop = handCrop(body, Hand::Left);
   check(crop.has_value(), "a hand is looked for beyond a seen elbow and wrist");
   if (crop)
   {
      const double half = crop->side * 0.5;
      auto holds = [&](Vec2 p) { return (std::abs(p.x - crop->centre.x) <= half) && (std::abs(p.y - crop->centre.y) <= half); };
      check(holds({100, 200}) && holds({100, 270}), "the hand's square holds the wrist and a fingertip a long hand away");
      check(holds({140, 230}) && holds({60, 230}), "the hand's square holds fingers spread to either side");
   }
   check(!handCrop(body, Hand::Right), "no hand is looked for where the arm was not seen");
}

void testFingerMapping(const Check& check)
{
   const Arm arm = makeArm();
   const BodyMapping mapping = autoMapBody(arm.rig, NearSide::Left);
   check(mapping[BodyPart::LeftHand] == arm.hand, "a bone named hand follows the hand");
   check(
      (mapping[fingerPart(Hand::Left, Finger::Index, 0)] == arm.index) &&
         (mapping[fingerPart(Hand::Left, Finger::Index, 1)] == arm.indexMiddle) &&
         (mapping[fingerPart(Hand::Left, Finger::Index, 2)] == arm.indexEnd),
      "a finger's bones follow its segments from the palm out"
   );
   check(mapping[fingerPart(Hand::Left, Finger::Thumb, 0)] == arm.thumb, "a finger without a side belongs to the hand it hangs from");
   check(mapping[BodyPart::RightHand] == unmapped, "a hand the character lacks stays unmapped");
   check(mapping[fingerPart(Hand::Left, Finger::Middle, 0)] == unmapped, "a bone named like the middle of the spine is no finger");
   check(mapping.mapsHands(), "a character with hand bones asks for the fingers");

   Rig noHands = arm.rig;
   noHands.bones.resize(static_cast<size_t>(arm.hand));
   check(!autoMapBody(noHands, NearSide::Left).mapsHands(), "a character without hands does not ask for the fingers");
}

void testFingerRetarget(const Check& check)
{
   const Arm arm = makeArm();
   const BodyMapping mapping = autoMapBody(arm.rig, NearSide::Left);
   BodyTrack track;
   track.videoWidth = 640;
   track.videoHeight = 480;
   track.frames = {armFrame(false), armFrame(true), armFrame(true)};
   for (int j = bodyJointCount; j < jointCount; ++j)
   {
      track.frames[2].joints[j].confidence = 0;
   }
   RetargetSettings settings;
   settings.facing = Facing::AsFilmed;
   settings.endSeconds = track.lastSeconds();
   const RetargetPlan plan = planRetarget(arm.rig, mapping, track, settings);
   const Pose setup = setupPose(arm.rig);

   const Pose straight = retargetPose(arm.rig, plan, track.frames[0], 0, setup);
   check(nearDegrees(worldDegrees(arm.rig, straight, arm.hand), -90), "a hand pointing down turns its bone down");
   check(nearDegrees(worldDegrees(arm.rig, straight, arm.indexMiddle), -90), "a straight finger points along the hand");

   const Pose bent = retargetPose(arm.rig, plan, track.frames[1], 0, setup);
   check(nearDegrees(worldDegrees(arm.rig, bent, arm.hand), 0), "a hand bent at the wrist turns its bone with it");
   check(nearDegrees(worldDegrees(arm.rig, bent, arm.index), -90), "each finger segment follows its own joints");
   check(nearDegrees(worldDegrees(arm.rig, bent, arm.indexMiddle), 0), "a bent finger bends its bone");

   const Pose lost = retargetPose(arm.rig, plan, track.frames[2], 0, setup);
   check(lost.bones[arm.indexMiddle].rotation == setup.bones[arm.indexMiddle].rotation, "fingers that were not seen keep their pose");

   BodyTrack bodyOnly = track;
   bodyOnly.frames.pop_back();
   for (BodyFrame& body : bodyOnly.frames)
   {
      for (int j = bodyJointCount; j < jointCount; ++j)
      {
         body.joints[j].confidence = 0;
      }
   }
   const RetargetPlan bodyPlan = planRetarget(arm.rig, mapping, bodyOnly, settings);
   check(
      std::ranges::find(bodyPlan.turnedBones, arm.hand) == bodyPlan.turnedBones.end(),
      "without tracked fingers, hand and finger bones get no keys"
   );
}

void testFingerDetector(const Check& check)
{
   auto detector = createPoseDetector(FingerTracking::On);
#ifdef KINETIK_HAS_POSE_TRACKING
   check(!missingFingerTracking().has_value(), "the hand model comes with the pose model");
   check(detector.has_value(), "the pose and hand models load" + (detector ? std::string() : ": " + detector.error()));
   if (detector)
   {
      Image empty(320, 240);
      empty.clear({40, 40, 40, 255});
      BodyTrack track;
      track.frames.push_back((*detector)->detect(empty));
      check(!hasFingers(track), "an empty picture shows no fingers");
   }
#else
   check(!detector.has_value() && missingFingerTracking().has_value(), "without pose tracking, fingers are not tracked either");
#endif
}
}  // namespace

void testFingerTracking(const Check& check)
{
   testHandCrop(check);
   testFingerMapping(check);
   testFingerRetarget(check);
   testFingerDetector(check);
}
