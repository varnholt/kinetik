#include "motion_tests.h"

#include "check.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "core/pose.h"
#include "core/project.h"
#include "motion/body_mapping.h"
#include "motion/camera_pan.h"
#include "motion/key_reduction.h"
#include "motion/live_follow.h"
#include "motion/live_tracking.h"
#include "motion/motion_bake.h"
#include "motion/motion_retarget.h"
#include "motion/motion_smoothing.h"
#include "motion/performance_take.h"
#include "motion/pose_detector.h"
#include "motion/video_reader.h"

namespace
{
MotionTestCounts counts;

void check(bool condition, const std::string& what)
{
   ++counts.checks;
   if (!condition)
   {
      ++counts.failures;
      std::printf("FAILED: %s\n", what.c_str());
   }
}

// Motion from video measures the person over the whole clip and smooths each moment with the
// frames before and after it; live, only the frames before are known. Both stay within a few
// degrees of the filmed walk (see testWalkRetarget), so they differ by a few degrees at most.
// On a busy machine the pictures also arrive unevenly, which the live smoothing feels: up to about
// 10 degrees at the worst moment on a shared build server. A wrong mapping is off by tens.
constexpr double liveWorstDegrees = 15.0;
constexpr double liveAverageDegrees = 3.0;

bool near(double a, double b, double tolerance)
{
   return std::abs(a - b) <= tolerance;
}

// A side-view character facing right, like the example player: IK legs, plain (FK) arms.
struct Character
{
   Rig rig;
   int pelvis = 0;
   int torso = 0;
   int head = 0;
   int upperArmFront = 0;
   int forearmFront = 0;
   int thighFront = 0;
   int shinFront = 0;
   int bootFront = 0;
   int thighBack = 0;
   int shinBack = 0;
};

Character makeCharacter()
{
   Character c;
   Rig& rig = c.rig;
   auto add = [&](const char* name, int parent, Vec2 position, double rotation, double length)
   {
      rig.bones.push_back({name, parent, position, rotation, {1, 1}, length, ""});
      return static_cast<int>(rig.bones.size()) - 1;
   };
   add("root", -1, {}, 0, 0);
   c.pelvis = add("pelvis", 0, {0, 95}, 90, 10);
   c.torso = add("torso", c.pelvis, {10, 0}, 0, 80);
   c.head = add("head", c.torso, {80, 0}, 0, 30);
   c.upperArmFront = add("upperarm_front", c.torso, {75, 0}, 180, 40);
   c.forearmFront = add("forearm_front", c.upperArmFront, {40, 0}, 0, 35);
   const int upperArmBack = add("upperarm_back", c.torso, {75, 0}, 180, 40);
   add("forearm_back", upperArmBack, {40, 0}, 0, 35);
   c.thighFront = add("thigh_front", c.pelvis, {0, 0}, 180, 48);
   c.shinFront = add("shin_front", c.thighFront, {48, 0}, 0, 47);
   c.bootFront = add("boot_front", c.shinFront, {47, 0}, 90, 20);
   c.thighBack = add("thigh_back", c.pelvis, {0, 0}, 180, 48);
   c.shinBack = add("shin_back", c.thighBack, {48, 0}, 0, 47);
   add("boot_back", c.shinBack, {47, 0}, 90, 20);
   const int footFront = add("ik_foot_front", 0, {}, 0, 0);
   const int footBack = add("ik_foot_back", 0, {}, 0, 0);
   const WorldPose world = solveWorld(rig, setupPose(rig));
   rig.bones[footFront].position = world.tip(c.shinFront, 47);
   rig.bones[footBack].position = world.tip(c.shinBack, 47);
   rig.ikConstraints.push_back({.name = "leg_front_ik", .bones = {c.thighFront, c.shinFront}, .target = footFront, .setup = {}});
   rig.ikConstraints.push_back({.name = "leg_back_ik", .bones = {c.thighBack, c.shinBack}, .target = footBack, .setup = {}});
   return c;
}

// A person walking to the right (or left) across the picture, filmed from the side: one step
// cycle per `period` seconds. Angles are measured from straight down, forwards positive.
struct WalkShape
{
   double period = 1.0;
   double seconds = 3.0;
   double framesPerSecond = 30.0;
   double speed = 0;  // video pixels per second
   bool facesRight = true;
   double thighSwing = 25;  // degrees
};

constexpr double torsoLength = 100;
constexpr double thighLength = 50;
constexpr double shinLength = 50;
constexpr double upperArmLength = 40;
constexpr double forearmLength = 35;

double thighAngle(const WalkShape& shape, double t, bool isLeft)
{
   const double phase = 2 * std::numbers::pi * t / shape.period;
   return (isLeft ? 1.0 : -1.0) * shape.thighSwing * std::sin(phase);
}

double kneeBend(const WalkShape& shape, double t, bool isLeft)
{
   const double phase = 2 * std::numbers::pi * t / shape.period + (isLeft ? 0.0 : std::numbers::pi);
   return 20 + 15 * std::cos(phase);
}

// A direction `degrees` forwards from straight down, in video space (y down).
Vec2 downwards(double degrees, double forward)
{
   const double r = degreesToRadians(degrees);
   return {std::sin(r) * forward, std::cos(r)};
}

BodyTrack makeWalk(const WalkShape& shape)
{
   BodyTrack track;
   track.framesPerSecond = shape.framesPerSecond;
   track.videoWidth = 640;
   track.videoHeight = 480;
   const double forward = shape.facesRight ? 1.0 : -1.0;
   const int frames = static_cast<int>(shape.seconds * shape.framesPerSecond);
   for (int f = 0; f < frames; ++f)
   {
      const double t = f / shape.framesPerSecond;
      const double phase = 2 * std::numbers::pi * t / shape.period;
      BodyFrame body;
      auto set = [&](Joint joint, Vec2 position) { body[joint] = {position, 0.9}; };
      const Vec2 hips{320 + forward * shape.speed * t, 300 + 3 * std::cos(2 * phase)};
      const Vec2 neck = hips + Vec2{forward * 5, -torsoLength};
      set(Joint::HipCentre, hips);
      set(Joint::Neck, neck);
      set(Joint::HeadTop, neck + Vec2{0, -30});
      set(Joint::Nose, neck + Vec2{forward * 12, -15});
      set(Joint::LeftEar, neck + Vec2{0, -15});
      set(Joint::RightEar, neck + Vec2{0, -15});
      for (const bool isLeft : {true, false})
      {
         const double thigh = thighAngle(shape, t, isLeft);
         const Vec2 knee = hips + downwards(thigh, forward) * thighLength;
         const Vec2 ankle = knee + downwards(thigh - kneeBend(shape, t, isLeft), forward) * shinLength;
         const double arm = -thigh * 0.8;
         const Vec2 shoulder = neck + Vec2{0, 5};
         const Vec2 elbow = shoulder + downwards(arm, forward) * upperArmLength;
         set(isLeft ? Joint::LeftHip : Joint::RightHip, hips);
         set(isLeft ? Joint::LeftKnee : Joint::RightKnee, knee);
         set(isLeft ? Joint::LeftAnkle : Joint::RightAnkle, ankle);
         set(isLeft ? Joint::LeftHeel : Joint::RightHeel, ankle + Vec2{-forward * 4, 6});
         set(isLeft ? Joint::LeftBigToe : Joint::RightBigToe, ankle + Vec2{forward * 16, 6});
         set(isLeft ? Joint::LeftShoulder : Joint::RightShoulder, shoulder);
         set(isLeft ? Joint::LeftElbow : Joint::RightElbow, elbow);
         set(isLeft ? Joint::LeftWrist : Joint::RightWrist, elbow + downwards(arm + 30, forward) * forearmLength);
      }
      track.frames.push_back(body);
   }
   return track;
}

double worldAngle(const Rig& rig, const Animation& animation, double frame, int bone)
{
   const WorldPose world = solveWorld(rig, samplePose(rig, animation, frame));
   return directionDegrees(world.bones[bone].applyToDirection({1, 0}));
}

RetargetPlan planFor(const Character& c, const BodyTrack& track, bool keepsTravel = false)
{
   const BodyMapping mapping = autoMapBody(c.rig, nearSideOf(measureBody(track)));
   RetargetSettings settings;
   settings.keepsTravel = keepsTravel;
   settings.endSeconds = track.lastSeconds();
   return planRetarget(c.rig, mapping, track, settings);
}

void testKeyReduction()
{
   std::vector<double> ramp;
   for (int i = 0; i <= 20; ++i)
   {
      ramp.push_back(i * 3.0);
   }
   check(framesToKeep(ramp, 0.01) == std::vector<int>{0, 20}, "a steady turn needs a key at its start and end only");

   std::vector<double> wave;
   for (int i = 0; i <= 48; ++i)
   {
      wave.push_back(30 * std::sin(i * 2 * std::numbers::pi / 48));
   }
   const double tolerance = 0.5;
   const std::vector<int> kept = framesToKeep(wave, tolerance);
   double worst = 0;
   for (size_t k = 0; k + 1 < kept.size(); ++k)
   {
      for (int i = kept[k]; i <= kept[k + 1]; ++i)
      {
         const double t = static_cast<double>(i - kept[k]) / (kept[k + 1] - kept[k]);
         worst = std::max(worst, std::abs(wave[i] - (wave[kept[k]] + (wave[kept[k + 1]] - wave[kept[k]]) * t)));
      }
   }
   check(worst <= tolerance, "reduced keys stay within the tolerance of every frame");
   check(kept.size() < wave.size() / 2, "a smooth swing needs far fewer keys than frames");
   check(std::ranges::find(kept, 12) != kept.end() && std::ranges::find(kept, 36) != kept.end(), "the peaks of a swing are kept");
}

// How far keys stray from the samples they were made from, at worst.
template <typename Value, typename Distance>
double worstStray(const Keys<Value>& keys, const std::vector<Value>& samples, Distance distance)
{
   double worst = 0;
   for (size_t i = 0; i < samples.size(); ++i)
   {
      worst = std::max(worst, distance(*sampleKeys(keys, static_cast<double>(i)), samples[i]));
   }
   return worst;
}

void testEasedKeys()
{
   const auto difference = [](double a, double b) { return std::abs(a - b); };
   std::vector<double> ramp;
   for (int i = 0; i <= 20; ++i)
   {
      ramp.push_back(i * 3.0);
   }
   const Keys<double> rampKeys = easedKeys(ramp, 0.01);
   check(
      (rampKeys.size() == 2) && (rampKeys.front().curve.type == CurveType::Linear),
      "a steady turn gets a straight key at its start and end only"
   );

   std::vector<double> wave;
   for (int i = 0; i <= 48; ++i)
   {
      wave.push_back(30 * std::sin(i * 2 * std::numbers::pi / 48));
   }
   const double tolerance = 0.5;
   const Keys<double> waveKeys = easedKeys(wave, tolerance);
   check(worstStray(waveKeys, wave, difference) <= tolerance + 1e-6, "eased keys stay within the tolerance of every frame");
   check(waveKeys.size() < framesToKeep(wave, tolerance).size() / 2, "eased keys need far fewer keys than straight ones");
   check(
      std::ranges::any_of(waveKeys, [](const Key<double>& key) { return key.curve.type == CurveType::Bezier; }),
      "a swing eases between its keys"
   );

   std::vector<double> bump;
   for (int i = 0; i <= 24; ++i)
   {
      bump.push_back(20 * std::pow(std::sin(i * std::numbers::pi / 24), 2));
   }
   check(worstStray(easedKeys(bump, 0.2), bump, difference) <= 0.2 + 1e-6, "a move that returns to where it started is followed too");

   std::vector<Vec2> arc;
   for (int i = 0; i <= 30; ++i)
   {
      const double angle = i * std::numbers::pi / 30;
      arc.push_back({40 * std::cos(angle), 25 * std::sin(angle)});
   }
   const Keys<Vec2> arcKeys = easedKeys(arc, 0.3);
   check(
      worstStray(arcKeys, arc, [](Vec2 a, Vec2 b) { return lengthOf(a - b); }) <= 0.3 + 1e-6,
      "a move along an arc keeps within the tolerance, x and y each eased"
   );
   check(arcKeys.size() < arc.size() / 3, "an arc needs few move keys");
}

// Adds tracker-like jitter (up to 3 video pixels) to every joint.
void shake(BodyTrack& track)
{
   unsigned seed = 12345;
   auto noise = [&]
   {
      seed = seed * 1103515245u + 12345u;
      return (static_cast<double>((seed >> 16) % 1000) / 1000.0 - 0.5) * 6.0;
   };
   for (BodyFrame& body : track.frames)
   {
      for (JointSample& joint : body.joints)
      {
         joint.position = joint.position + Vec2{noise(), noise()};
      }
   }
}

double kneeError(const BodyTrack& track, const BodyTrack& truth)
{
   double sum = 0;
   for (size_t f = 0; f < track.frames.size(); ++f)
   {
      const double e = lengthOf(track.frames[f][Joint::RightKnee].position - truth.frames[f][Joint::RightKnee].position);
      sum += e * e;
   }
   return std::sqrt(sum / static_cast<double>(track.frames.size()));
}

void testSmoothing()
{
   BodyTrack still = makeWalk({});
   std::ranges::fill(still.frames, still.frames.front());
   const BodyTrack stillTruth = still;
   shake(still);
   const double stillBefore = kneeError(still, stillTruth);
   steadyTrack(still);
   check(kneeError(still, stillTruth) < stillBefore * 0.5, "smoothing removes most of the jitter of a joint at rest");

   BodyTrack walk = makeWalk({});
   const BodyTrack truth = walk;
   shake(walk);
   walk.frames[40][Joint::LeftWrist].confidence = 0.05;
   walk.frames[40][Joint::LeftWrist].position = {0, 0};
   const double before = kneeError(walk, truth);
   steadyTrack(walk);
   check(kneeError(walk, truth) < before * 0.9, "smoothing steadies a swinging leg without flattening its swing");
   check(
      lengthOf(walk.frames[40][Joint::LeftWrist].position - truth.frames[40][Joint::LeftWrist].position) < 5,
      "a joint lost for a frame is filled in from its neighbours"
   );
}

void testMapping()
{
   const Character c = makeCharacter();
   const BodyMapping facingRight = autoMapBody(c.rig, NearSide::Left);
   check(facingRight[BodyPart::LeftThigh] == c.thighFront, "front limbs follow the near side (left, facing right)");
   check(facingRight[BodyPart::RightThigh] == c.thighBack, "back limbs follow the far side");
   check(facingRight[BodyPart::LeftForearm] == c.forearmFront, "forearms are found by name");
   check(facingRight[BodyPart::LeftFoot] == c.bootFront, "boots count as feet");
   check(
      (facingRight[BodyPart::Hips] == c.pelvis) && (facingRight[BodyPart::Torso] == c.torso) && (facingRight[BodyPart::Head] == c.head),
      "pelvis, torso and head are found"
   );
   const BodyMapping facingLeft = autoMapBody(c.rig, NearSide::Right);
   check(facingLeft[BodyPart::RightThigh] == c.thighFront, "facing left, the right side is the near one");

   Rig generic;
   generic.bones.push_back({"root", -1, {}, 0, {1, 1}, 0, ""});
   generic.bones.push_back({"UpperArmL", 0, {}, 0, {1, 1}, 10, ""});
   generic.bones.push_back({"elbowBendThing", 1, {10, 0}, 0, {1, 1}, 10, ""});
   generic.bones.push_back({"leg.R", 0, {}, 0, {1, 1}, 10, ""});
   generic.bones.push_back({"lower_part", 3, {10, 0}, 0, {1, 1}, 10, ""});
   const BodyMapping named = autoMapBody(generic, NearSide::Left);
   check(named[BodyPart::LeftUpperArm] == 1, "camel case names with a side letter are understood");
   check(named[BodyPart::RightThigh] == 3, "a leg with a dotted side is a thigh");
   check(named[BodyPart::RightShin] == 4, "a limb's lower bone is found below it when its name says nothing");
}

void testWalkRetarget()
{
   const Character c = makeCharacter();
   const WalkShape shape;
   const BodyTrack walk = makeWalk(shape);
   const RetargetPlan plan = planFor(c, walk);
   check(!plan.isMirrored, "a person facing like the rig is not mirrored");

   BakeSettings bake;
   bake.framesPerSecond = 15;
   bake.detail = 1.0;
   const Animation animation = bakeMotion(c.rig, plan, walk, bake);
   double worstThigh = 0;
   double worstArm = 0;
   for (int frame = 0; frame < animation.frameCount; ++frame)
   {
      const double t = std::min(frame / bake.framesPerSecond, walk.lastSeconds());
      const double thigh = worldAngle(c.rig, animation, frame, c.thighFront);
      worstThigh = std::max(worstThigh, std::abs(wrapDegrees(thigh - (-90 + thighAngle(shape, t, true)))));
      const double arm = worldAngle(c.rig, animation, frame, c.upperArmFront);
      worstArm = std::max(worstArm, std::abs(wrapDegrees(arm - (-90 - 0.8 * thighAngle(shape, t, true)))));
   }
   check(worstThigh < 4, "the front thigh swings like the near leg (worst " + std::to_string(worstThigh) + " degrees)");
   check(worstArm < 1, "the front arm swings like the near arm (worst " + std::to_string(worstArm) + " degrees)");
   const Pose middle = samplePose(c.rig, animation, 7);
   check(!middle.ik[0].bendPositive, "a knee bending forwards on a right-facing rig is Spine's negative bend");

   const WorldPose world = solveWorld(c.rig, samplePose(c.rig, animation, 0));
   const double lowestAnkle = std::min(world.tip(c.shinFront, 47).y, world.tip(c.shinBack, 47).y);
   check(near(lowestAnkle, 0.0, 4.0), "the feet stay on the rig's ground (ankle at " + std::to_string(lowestAnkle) + ")");
}

// The example robot: a front view drawn facing right, its far leg standing back for depth, and
// IK on arms and legs.
std::filesystem::path relayExample()
{
   return std::filesystem::path(EXAMPLE_PROJECT_FILE).parent_path().parent_path().parent_path() / "relay" / "spine" / "relay.kinetik.json";
}

// How far the worst hand or foot of any frame stays from its IK target, in rig pixels.
double worstTargetMiss(const Rig& rig, const RetargetPlan& plan, const Animation& animation)
{
   double worst = 0;
   for (int frame = 0; frame < animation.frameCount; ++frame)
   {
      const WorldPose world = solveWorld(rig, samplePose(rig, animation, frame));
      for (const IkLimb& limb : plan.ikLimbs)
      {
         const IkConstraintData& ik = rig.ikConstraints[limb.constraint];
         const int lower = ik.bones[1];
         worst = std::max(worst, lengthOf(world.tip(lower, rig.bones[lower].length) - world.origin(ik.target)));
      }
   }
   return worst;
}

// A walk on the example robot (#213): the far leg, drawn standing back, cannot swing back as far
// as the person's, yet its foot stays on its target; and legs the tracker lost for a few frames
// keep walking with the places filled in around them instead of jumping back to the drawing.
void testWalkKeepsFeetOnTargets()
{
   auto relay = Project::open(relayExample());
   check(relay.has_value(), "the example robot opens");
   if (!relay)
   {
      return;
   }
   const Rig& rig = relay->spine.rig;
   const WalkShape shape;
   BodyTrack walk = makeWalk(shape);
   constexpr size_t firstLost = 10;
   constexpr size_t lastLost = 20;
   for (size_t frame = firstLost; frame <= lastLost; ++frame)
   {
      for (const Joint joint :
           {Joint::LeftKnee,
            Joint::LeftAnkle,
            Joint::LeftHeel,
            Joint::LeftBigToe,
            Joint::RightKnee,
            Joint::RightAnkle,
            Joint::RightHeel,
            Joint::RightBigToe})
      {
         walk.frames[frame][joint].confidence = 0;
      }
   }
   const BodyMapping mapping = autoMapBody(rig, nearSideOf(measureBody(walk)));
   RetargetSettings settings;
   settings.endSeconds = walk.lastSeconds();
   const RetargetPlan plan = planRetarget(rig, mapping, walk, settings);
   BakeSettings bake;
   bake.framesPerSecond = walk.framesPerSecond;
   bake.detail = 1.0;
   const Animation animation = bakeMotion(rig, plan, walk, bake);
   const double miss = worstTargetMiss(rig, plan, animation);
   check(miss < 1.0, "every hand and foot of the robot reaches its IK target (worst " + std::to_string(miss) + " px)");

   const BodyTrack seenWalk = makeWalk(shape);
   const Animation seen = bakeMotion(rig, planRetarget(rig, mapping, seenWalk, settings), seenWalk, bake);
   double worstLost = 0;
   for (size_t frame = firstLost; frame <= lastLost; ++frame)
   {
      for (const BodyPart part : {BodyPart::LeftThigh, BodyPart::RightThigh, BodyPart::LeftShin, BodyPart::RightShin})
      {
         const double f = static_cast<double>(frame);
         const int bone = mapping[part];
         worstLost = std::max(worstLost, std::abs(wrapDegrees(worldAngle(rig, animation, f, bone) - worldAngle(rig, seen, f, bone))));
      }
   }
   check(worstLost < 2.0, "legs the tracker lost for a moment walk on as if seen (worst " + std::to_string(worstLost) + " degrees off)");
}

void testWalkLoopAndDetail()
{
   const Character c = makeCharacter();
   const BodyTrack walk = makeWalk({});
   // From a stride (legs apart): half a cycle later the other leg is in front, which is no loop.
   const double stride = 0.25;
   const LoopMatch loop = findLoop(walk, stride, walk.lastSeconds());
   check(near(loop.endSeconds, stride + 1.0, 1.5 / 30), "one step cycle is found as the loop (" + std::to_string(loop.endSeconds) + " s)");
   check(isCleanLoop(loop), "a steady walk loops cleanly");

   RetargetSettings settings;
   settings.startSeconds = stride;
   settings.endSeconds = loop.endSeconds;
   const BodyMapping mapping = autoMapBody(c.rig, NearSide::Left);
   const RetargetPlan plan = planRetarget(c.rig, mapping, walk, settings);
   BakeSettings bake;
   bake.framesPerSecond = 12;
   bake.isLoop = true;
   bake.detail = 1.0;
   const Animation detailed = bakeMotion(c.rig, plan, walk, bake);
   check((detailed.frameCount == 12) && (detailed.loopMode == LoopMode::Loop), "a one-second loop at 12 fps has 12 frames");
   const Pose first = samplePose(c.rig, detailed, 0);
   const Pose end = samplePose(c.rig, detailed, 12);
   check(near(first.bones[c.torso].rotation, end.bones[c.torso].rotation, 1e-9), "the loop closes on its first pose");

   bake.detail = 0.0;
   const Animation coarse = bakeMotion(c.rig, plan, walk, bake);
   check(keyCount(coarse) < keyCount(detailed), "less detail gives fewer keys");
   const int channels = static_cast<int>(plan.turnedBones.size() + plan.movedBones.size());
   check(keyCount(coarse) < channels * 13 / 2, "at low detail, at most about half the frames carry keys");
}

// A person who stands in their first pose before walking off (#228): the loop starts where they
// set off and is one step cycle, not the moment they still stand. Someone who never moves gives
// no loop at all.
void testLoopAfterStandingStill()
{
   const BodyTrack walk = makeWalk({});
   const double stride = 0.25;
   const auto strideFrame = static_cast<size_t>(std::lround(stride * walk.framesPerSecond));
   constexpr double standingSeconds = 0.4;
   const auto standingFrames = static_cast<size_t>(std::lround(standingSeconds * walk.framesPerSecond));
   BodyTrack held = walk;
   held.frames.erase(held.frames.begin(), held.frames.begin() + static_cast<std::ptrdiff_t>(strideFrame));
   held.frames.insert(held.frames.begin(), standingFrames, held.frames.front());
   const LoopMatch loop = findLoop(held, 0, held.lastSeconds());
   // a stride is the slowest moment of a walk: the start may slip a frame or two into it
   const bool startsAtSettingOff = (loop.startSeconds > standingSeconds - 0.05) && (loop.startSeconds < standingSeconds + 0.1);
   check(startsAtSettingOff, "the loop starts where the person sets off (" + std::to_string(loop.startSeconds) + " s)");
   check(
      near(loop.endSeconds - loop.startSeconds, 1.0, 1.5 / held.framesPerSecond),
      "the loop is one step cycle (" + std::to_string(loop.endSeconds - loop.startSeconds) + " s)"
   );
   check(isCleanLoop(loop), "the walk after standing loops cleanly");

   BodyTrack still = walk;
   std::ranges::fill(still.frames, walk.frames.front());
   const LoopMatch none = findLoop(still, 0, still.lastSeconds());
   check(!none.hasMove && !isCleanLoop(none), "someone standing still gives no loop");
}

void testTravelAndFacing()
{
   const Character c = makeCharacter();
   WalkShape shape;
   shape.speed = 120;
   const BodyTrack walk = makeWalk(shape);
   BakeSettings bake;
   bake.framesPerSecond = 12;
   bake.detail = 1.0;
   const Animation inPlace = bakeMotion(c.rig, planFor(c, walk, false), walk, bake);
   const Animation travelling = bakeMotion(c.rig, planFor(c, walk, true), walk, bake);
   const double scale = (48.0 + 47.0) / (thighLength + shinLength);
   const int last = travelling.frameCount - 1;
   const Vec2 travelled = *sampleKeys(travelling.bones.at(c.pelvis).translate, last);
   const auto pelvisKeys = inPlace.bones.find(c.pelvis);
   const Vec2 stayed = (pelvisKeys == inPlace.bones.end()) ? Vec2{} : sampleKeys(pelvisKeys->second.translate, last).value_or(Vec2{});
   check(near(travelled.x, shape.speed * 3.0 * scale * last / (last + 1.0), 8), "kept travel moves the hips along with the person");
   check(std::abs(stayed.x) < 4, "in place, the hips stay over the setup position");

   WalkShape leftwards = shape;
   leftwards.facesRight = false;
   const BodyTrack mirroredWalk = makeWalk(leftwards);
   const RetargetPlan mirroredPlan = planFor(c, mirroredWalk, false);
   check(mirroredPlan.isMirrored, "a person facing away from the rig's direction is mirrored");
   const Animation turned = bakeMotion(c.rig, mirroredPlan, mirroredWalk, bake);
   double worst = 0;
   for (int frame = 0; frame < inPlace.frameCount; ++frame)
   {
      // Filmed from the other side, the camera sees the right leg: it is the rig's front leg now.
      worst = std::max(worst, std::abs(worldAngle(c.rig, turned, frame, c.thighFront) - worldAngle(c.rig, inPlace, frame, c.thighBack)));
   }
   check(worst < 1, "a walk filmed from the other side gives the same movement (worst " + std::to_string(worst) + " degrees)");
}

// A textured wall seen through a camera that has panned `pan` pixels to the right, with a plain
// figure standing still in the middle of the picture.
Image pannedFrame(double pan, int width, int height)
{
   const auto cellValue = [](int cx, int cy)
   {
      unsigned hash = static_cast<unsigned>(cx) * 73856093u ^ static_cast<unsigned>(cy) * 19349663u;
      hash = (hash ^ (hash >> 13)) * 1274126177u;
      return static_cast<double>(hash % 256u);
   };
   constexpr double cell = 6.0;
   Image image(width, height);
   for (int y = 0; y < height; ++y)
   {
      for (int x = 0; x < width; ++x)
      {
         const double sx = (x + pan + 1000.0) / cell;
         const double sy = y / cell;
         const int cx = static_cast<int>(std::floor(sx));
         const int cy = static_cast<int>(std::floor(sy));
         const double fx = sx - cx;
         const double fy = sy - cy;
         const double top = cellValue(cx, cy) * (1 - fx) + cellValue(cx + 1, cy) * fx;
         const double bottom = cellValue(cx, cy + 1) * (1 - fx) + cellValue(cx + 1, cy + 1) * fx;
         const auto grey = static_cast<uint8_t>(std::lround(top * (1 - fy) + bottom * fy));
         const bool isFigure = (std::abs(x - width / 2) < 12) && (y > height / 5) && (y < height * 4 / 5);
         image.at(x, y) = isFigure ? Rgba{200, 60, 60, 255} : Rgba{grey, grey, grey, 255};
      }
   }
   return image;
}

void testCameraPan()
{
   constexpr int width = 160;
   constexpr int height = 100;
   constexpr double panPerFrame = 2.5;
   BodyTrack still;
   std::vector<Image> panning;
   std::vector<Image> steady;
   for (int i = 0; i < 12; ++i)
   {
      BodyFrame figure;
      figure[Joint::Neck] = {{width / 2.0, height / 5.0 + 4}, 1};
      figure[Joint::HipCentre] = {{width / 2.0, height / 2.0}, 1};
      figure[Joint::LeftWrist] = {{width / 2.0 - 10, height / 2.0}, 1};
      figure[Joint::RightWrist] = {{width / 2.0 + 10, height / 2.0}, 1};
      figure[Joint::LeftAnkle] = {{width / 2.0, height * 4 / 5.0 - 4}, 1};
      still.frames.push_back(figure);
      panning.push_back(pannedFrame(i * panPerFrame, width, height));
      steady.push_back(pannedFrame(0, width, height));
   }
   const std::vector<Vec2> shift = measureBackgroundShift(panning, still);
   const double expected = -panPerFrame * 11;
   check(
      near(shift.back().x, expected, 1.0) && near(shift.back().y, 0.0, 1.0),
      "a camera panning right is measured from the background sliding left (" + std::to_string(shift.back().x) + " px)"
   );
   check(
      std::ranges::all_of(measureBackgroundShift(steady, still), [](Vec2 s) { return s == Vec2{}; }), "a still camera measures no movement"
   );

   // The same walk, once filmed from a fixed spot and once by a camera that kept the hips in the
   // middle of the picture: kept travel moves the hips just as far.
   const Character c = makeCharacter();
   WalkShape shape;
   shape.speed = 120;
   const BodyTrack walk = makeWalk(shape);
   BodyTrack followed = walk;
   const double startHip = walk.frames.front()[Joint::HipCentre].position.x;
   for (BodyFrame& body : followed.frames)
   {
      const Vec2 cameraMove{body[Joint::HipCentre].position.x - startHip, 0};
      for (JointSample& joint : body.joints)
      {
         joint.position = joint.position - cameraMove;
      }
      followed.backgroundShift.push_back(Vec2{} - cameraMove);
   }
   check(hasCameraMoved(followed) && !hasCameraMoved(walk), "a camera that followed the person is told from a still one");
   BakeSettings bake;
   bake.framesPerSecond = 12;
   bake.detail = 1.0;
   const Animation fixed = bakeMotion(c.rig, planFor(c, walk, true), walk, bake);
   const Animation panned = bakeMotion(c.rig, planFor(c, followed, true), followed, bake);
   const int last = fixed.frameCount - 1;
   const Vec2 fixedTravel = *sampleKeys(fixed.bones.at(c.pelvis).translate, last);
   const Vec2 pannedTravel = *sampleKeys(panned.bones.at(c.pelvis).translate, last);
   check(
      near(pannedTravel.x, fixedTravel.x, 2.0),
      "a walk filmed by a following camera travels as far as one filmed from a fixed spot (" + std::to_string(pannedTravel.x) + " and " +
         std::to_string(fixedTravel.x) + ")"
   );
}

void testPlaceMotion()
{
   Animation target;
   target.frameCount = 12;
   for (const int frame : {0, 5, 10})
   {
      setKey(target.bones[1].rotate, frame, 1.0 * frame);
   }
   Animation motion;
   motion.frameCount = 3;
   setKey(motion.bones[1].rotate, 0, 100.0);
   setKey(motion.bones[1].rotate, 2, 200.0);
   placeMotion(target, motion, 4);
   std::vector<int> frames;
   for (const auto& key : target.bones[1].rotate)
   {
      frames.push_back(key.frame);
   }
   check(frames == std::vector<int>{0, 4, 6, 10}, "placed motion replaces the keys in its range only");
   check(near(*sampleKeys(target.bones[1].rotate, 6), 200, 1e-9), "placed keys land at their offset");
}

// A camera that shows a recorded clip at the clip's pace. Its pictures are tiny and carry their
// frame number in the colour, for the detector below. It shows the next picture only once the
// last one was taken: a busy test machine would drop pictures otherwise, as a slow computer drops
// them from a real camera, and the keys would not compare.
class ClipCamera : public VideoReader
{
public:
   ClipCamera(int frameCount, double framesPerSecond, const std::atomic<int>& taken) : _frameCount(frameCount), _taken(taken)
   {
      _info = {pictureSide, pictureSide, framesPerSecond, frameCount / framesPerSecond};
   }

   const VideoInfo& info() const override
   {
      return _info;
   }

   std::optional<Image> nextFrame() override
   {
      if (_shown == _frameCount)
      {
         return std::nullopt;
      }
      while (_taken < _shown)
      {
         std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      if (_shown == 0)
      {
         _start = std::chrono::steady_clock::now();
      }
      std::this_thread::sleep_until(
         _start +
         std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(_shown / _info.framesPerSecond))
      );
      Image picture(pictureSide, pictureSide);
      picture.clear({static_cast<uint8_t>(_shown % 256), static_cast<uint8_t>(_shown / 256), 0, 255});
      ++_shown;
      return picture;
   }

   static int frameOf(const Image& picture)
   {
      return picture.at(0, 0).r + picture.at(0, 0).g * 256;
   }

private:
   static constexpr int pictureSide = 2;
   VideoInfo _info;
   int _frameCount;
   const std::atomic<int>& _taken;
   int _shown = 0;
   std::chrono::steady_clock::time_point _start;
};

// Finds the body of the clip's frame the picture shows, as a perfect tracker would.
class ClipDetector : public PoseDetector
{
public:
   explicit ClipDetector(const BodyTrack& clip) : _clip(clip)
   {
   }

   BodyFrame detect(const Image& frame) override
   {
      return _clip.frames[static_cast<size_t>(ClipCamera::frameOf(frame))];
   }

private:
   const BodyTrack& _clip;
};

// The live camera records the same movement as motion from video makes of the same clip: a walk
// shown to a (fake) camera at its own pace, tracked live, followed by the character and recorded
// over one step, against the step baked from the clip.
void testLiveCameraMatchesVideo()
{
   const Character c = makeCharacter();
   WalkShape shape;
   shape.seconds = 2.5;
   const BodyTrack walk = makeWalk(shape);
   constexpr double recordFrom = 1.0;  // the second before is for measuring the person
   constexpr double animationRate = 12;

   RetargetSettings settings;
   settings.startSeconds = recordFrom;
   settings.endSeconds = recordFrom + shape.period;
   const RetargetPlan plan = planRetarget(c.rig, autoMapBody(c.rig, nearSideOf(measureBody(walk))), walk, settings);
   BakeSettings bake;
   bake.framesPerSecond = animationRate;
   bake.detail = 1.0;
   const Animation fromVideo = bakeMotion(c.rig, plan, walk, bake);

   std::atomic<int> taken = 0;
   LiveTracking tracking;
   tracking.setMirrored(false);
   tracking.start(
      [&] { return std::make_unique<ClipCamera>(static_cast<int>(walk.frames.size()), walk.framesPerSecond, taken); },
      [&] { return std::make_unique<ClipDetector>(walk); }
   );
   Animation live;
   live.frameCount = fromVideo.frameCount;
   live.frameMilliseconds = fromVideo.frameMilliseconds;
   LiveFollower follower;
   PerformanceTake take;
   for (;;)
   {
      // read first: once tracking has ended, its last picture is waiting already
      const bool wasRunning = tracking.isRunning();
      const std::optional<LiveFrame> frame = tracking.takeLatest();
      if (!frame)
      {
         if (!wasRunning)
         {
            break;
         }
         std::this_thread::sleep_for(std::chrono::milliseconds(1));
         continue;
      }
      taken = ClipCamera::frameOf(frame->picture) + 1;
      const double seconds = ClipCamera::frameOf(frame->picture) / walk.framesPerSecond;
      follower.addBody(frame->body, seconds);
      if (seconds < recordFrom)
      {
         continue;
      }
      if (!follower.canFollow())
      {
         follower.plan(c.rig, {}, true);  // once, from the second before: slow machines would miss pictures otherwise
      }
      const int animationFrame = static_cast<int>(std::lround((seconds - recordFrom) * animationRate));
      if (animationFrame < live.frameCount)
      {
         const Pose pose = follower.follow(c.rig, frame->body, samplePose(c.rig, live, animationFrame));
         take.capture(animationFrame, pose, follower.followedBones(), follower.followedConstraints());
      }
   }
   check(tracking.error().empty(), "the camera clip is tracked to its end" + tracking.error());
   writeTake(c.rig, live, take, {.detail = 1.0, .smoothing = 0});

   double worst = 0;
   double sum = 0;
   int count = 0;
   for (int frame = 0; frame < live.frameCount; ++frame)
   {
      for (const int bone : {c.torso, c.upperArmFront, c.forearmFront, c.thighFront, c.shinFront, c.thighBack, c.shinBack})
      {
         const double difference = std::abs(wrapDegrees(worldAngle(c.rig, live, frame, bone) - worldAngle(c.rig, fromVideo, frame, bone)));
         worst = std::max(worst, difference);
         sum += difference;
         ++count;
      }
   }
   const double average = sum / count;
   check(
      (worst < liveWorstDegrees) && (average < liveAverageDegrees),
      "a step recorded live matches the step from the video (worst " + std::to_string(worst) + ", on average " + std::to_string(average) +
         " degrees)"
   );
}

// Writes a short test clip with FFmpeg when it is installed, and reads it back.
// A video whose width is no multiple of 16, as cut from a photo or a GIF: decoders pad such
// frames, and reading the padding as picture slants every row. Left half white, right half black.
void testOddSizedVideo()
{
   constexpr int width = 404;
   constexpr int height = 226;
   const std::filesystem::path clip = testTempRoot() / "kinetik_odd_size.mp4";
   const std::string command = "ffmpeg -v error -y -f lavfi -i color=c=black:size=" + std::to_string(width) + "x" + std::to_string(height) +
                               ":rate=10 -vf drawbox=x=0:y=0:w=" + std::to_string(width / 2) + ":h=" + std::to_string(height) +
                               ":color=white:t=fill -t 0.5 -pix_fmt yuv420p \"" + clip.string() + "\"";
   if (std::system(command.c_str()) != 0)
   {
      return;
   }
   auto reader = openVideo(clip, width);
   const std::optional<Image> frame = reader ? (*reader)->nextFrame() : std::nullopt;
   check(frame && (frame->width == width) && (frame->height == height), "an odd-sized video keeps its size");
   if (frame)
   {
      constexpr uint8_t bright = 200;
      constexpr uint8_t dark = 50;
      const auto isWhite = [&](int x, int y) { return frame->at(x, y).r > bright; };
      const auto isBlack = [&](int x, int y) { return frame->at(x, y).r < dark; };
      const int left = width / 4;
      const int right = width * 3 / 4;
      const int bottom = height - 4;
      check(
         isWhite(left, 4) && isWhite(left, bottom) && isBlack(right, 4) && isBlack(right, bottom),
         "the rows of an odd-sized video stay straight"
      );
   }
   reader = std::unexpected(std::string());
   std::filesystem::remove(clip);
}

void testVideoReader()
{
   const std::filesystem::path clip = testTempRoot() / "kinetik_motion_test.mp4";
   const std::string command =
      "ffmpeg -v error -y -f lavfi -i testsrc=size=160x120:rate=10 -t 1 -pix_fmt yuv420p \"" + clip.string() + "\"";
   if (std::system(command.c_str()) != 0)
   {
      std::printf("  (FFmpeg not installed: the video reader is not checked)\n");
      return;
   }
   auto reader = openVideo(clip, 80);
   check(reader.has_value(), "a video file opens");
   if (!reader)
   {
      return;
   }
   check(((*reader)->info().width == 80) && ((*reader)->info().height == 60), "frames are scaled to the size asked for");
   check(near((*reader)->info().framesPerSecond, 10, 0.01), "the frame rate is read");
   int frames = 0;
   while ((*reader)->nextFrame())
   {
      ++frames;
   }
   check(frames == 10, "every frame is read (" + std::to_string(frames) + ")");
   reader->reset();
   std::filesystem::remove(clip);
   testOddSizedVideo();
}

void testPoseDetector()
{
   auto detector = createPoseDetector();
#ifdef KINETIK_HAS_POSE_TRACKING
   check(detector.has_value(), "the pose model loads" + (detector ? std::string() : ": " + detector.error()));
   if (detector)
   {
      Image empty(320, 240);
      empty.clear({40, 40, 40, 255});
      const BodyFrame body = (*detector)->detect(empty);
      int seen = 0;
      for (const JointSample& joint : body.joints)
      {
         seen += isSeen(joint) ? 1 : 0;
      }
      check(seen < jointCount / 2, "an empty picture shows no person");
   }
#else
   check(!detector.has_value() && !detector.error().empty(), "without pose tracking, the detector says what is missing");
#endif
}

}  // namespace

MotionTestCounts runMotionTests()
{
   testKeyReduction();
   testEasedKeys();
   testSmoothing();
   testMapping();
   testWalkRetarget();
   testWalkKeepsFeetOnTargets();
   testWalkLoopAndDetail();
   testLoopAfterStandingStill();
   testTravelAndFacing();
   testCameraPan();
   testPlaceMotion();
   testLiveCameraMatchesVideo();
   testVideoReader();
   testPoseDetector();
   return counts;
}
