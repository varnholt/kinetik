#include "motion/motion_retarget.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr double upDegrees = 90.0;
constexpr double rightDegrees = 0.0;
constexpr double leftDegrees = 180.0;
// An aim target this far along the wanted direction; any length works, it only sets a direction.
constexpr double aimDistance = 100.0;
// An arm or leg bent less than this (sine of the angle at the joint) keeps the bend it had.
constexpr double clearBend = 0.15;
// IK targets stay this much inside an arm's or leg's full length, so the hand or foot reaches them.
constexpr double reachableShare = 0.999;

struct Limb
{
   BodyPart upper;
   BodyPart lower;
};

constexpr Limb limbs[] = {
   {BodyPart::LeftUpperArm, BodyPart::LeftForearm},
   {BodyPart::RightUpperArm, BodyPart::RightForearm},
   {BodyPart::LeftThigh, BodyPart::LeftShin},
   {BodyPart::RightThigh, BodyPart::RightShin},
};

constexpr BodyPart feet[] = {BodyPart::LeftFoot, BodyPart::RightFoot};
constexpr BodyPart thighs[] = {BodyPart::LeftThigh, BodyPart::RightThigh};
constexpr BodyPart shins[] = {BodyPart::LeftShin, BodyPart::RightShin};

double boneWorldLength(const Rig& rig, const WorldPose& world, int bone)
{
   return lengthOf(world.tip(bone, rig.bones[bone].length) - world.origin(bone));
}

double boneWorldAngle(const WorldPose& world, int bone)
{
   return directionDegrees(world.bones[bone].applyToDirection({1, 0}));
}

bool isArm(BodyPart part)
{
   return (part == BodyPart::LeftUpperArm) || (part == BodyPart::RightUpperArm);
}

double personLimbLength(const BodyMeasures& measures, BodyPart upper)
{
   return isArm(upper) ? (measures.upperArm + measures.forearm) : (measures.thigh + measures.shin);
}

// The two-bone IK constraint whose chain is exactly these bones, or -1.
int ikConstraintOf(const Rig& rig, int upper, int lower)
{
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const std::vector<int>& bones = rig.ikConstraints[i].bones;
      if ((bones.size() == 2) && (bones[0] == upper) && (bones[1] == lower))
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

double restDegrees(RestDirection rest, bool rigFacesRight)
{
   switch (rest)
   {
      case RestDirection::Up:
         return upDegrees;
      case RestDirection::Forward:
         return rigFacesRight ? rightDegrees : leftDegrees;
      case RestDirection::AlongBone:
         break;
   }
   return 0;
}

bool decideMirror(Facing facing, const BodyMeasures& measures, bool rigFacesRight)
{
   switch (facing)
   {
      case Facing::AsFilmed:
         return false;
      case Facing::Mirrored:
         return true;
      case Facing::Auto:
         break;
   }
   return facesSideways(measures) && ((measures.facing > 0) != rigFacesRight);
}

// Least-squares line through the hip centre's x over the clip: how far the person walks.
void measureTravel(const BodyTrack& track, const RetargetSettings& settings, RetargetPlan& plan)
{
   const double fps = track.framesPerSecond;
   const size_t first = static_cast<size_t>(std::max(0.0, std::floor(settings.startSeconds * fps)));
   const size_t last = std::min(track.frames.size(), static_cast<size_t>(std::ceil(settings.endSeconds * fps)) + 1);
   double sumT = 0;
   double sumX = 0;
   double sumTT = 0;
   double sumTX = 0;
   double count = 0;
   for (size_t i = first; i < last; ++i)
   {
      const double t = static_cast<double>(i) / fps;
      const double x = jointPosition(track.frames[i], Joint::HipCentre).x;
      sumT += t;
      sumX += x;
      sumTT += t * t;
      sumTX += t * x;
      count += 1;
   }
   plan.travelStart = jointPosition(bodyAt(track, settings.startSeconds), Joint::HipCentre).x;
   plan.travelStartSeconds = settings.startSeconds;
   const double spread = count * sumTT - sumT * sumT;
   plan.travelSlope = (spread > 0) ? (count * sumTX - sumT * sumX) / spread : 0.0;
}

// Rig sizes from the setup pose: leg length for the scale, where the ankles rest, where the hips sit.
void measureRig(const Rig& rig, const BodyMapping& mapping, const WorldPose& world, RetargetPlan& plan, double& rigLeg)
{
   std::vector<double> legs;
   std::vector<double> ankles;
   std::vector<Vec2> hipJoints;
   for (size_t side = 0; side < std::size(thighs); ++side)
   {
      const int thigh = mapping[thighs[side]];
      const int shin = mapping[shins[side]];
      if ((thigh == unmapped) || (shin == unmapped))
      {
         continue;
      }
      legs.push_back(boneWorldLength(rig, world, thigh) + boneWorldLength(rig, world, shin));
      ankles.push_back(world.tip(shin, rig.bones[shin].length).y);
      hipJoints.push_back(world.origin(thigh));
   }
   rigLeg = legs.empty() ? 0.0 : *std::ranges::max_element(legs);
   plan.rigAnkleHeight = ankles.empty() ? 0.0 : *std::ranges::min_element(ankles);
   const int hips = mapping[BodyPart::Hips];
   plan.hipsSetupWorld = (hips == unmapped) ? Vec2{} : world.origin(hips);
   if (!hipJoints.empty())
   {
      Vec2 sum;
      for (const Vec2 p : hipJoints)
      {
         sum = sum + p;
      }
      plan.hipJointOffset = plan.hipsSetupWorld - sum * (1.0 / static_cast<double>(hipJoints.size()));
   }
}

void chooseScale(const Rig& rig, const BodyMapping& mapping, const WorldPose& world, double rigLeg, RetargetPlan& plan)
{
   const double personLeg = plan.measures.thigh + plan.measures.shin;
   const int torso = mapping[BodyPart::Torso];
   const double rigTorso = (torso == unmapped) ? 0.0 : boneWorldLength(rig, world, torso);
   if ((rigLeg > 0) && (personLeg > 0))
   {
      plan.scale = rigLeg / personLeg;
      plan.bodyLength = rigLeg;
   }
   else if ((rigTorso > 0) && (plan.measures.torso > 0))
   {
      plan.scale = rigTorso / plan.measures.torso;
      plan.bodyLength = rigTorso;
   }
}

void planLimbs(const Rig& rig, const BodyMapping& mapping, const WorldPose& world, RetargetPlan& plan)
{
   for (const Limb& limb : limbs)
   {
      const int upper = mapping[limb.upper];
      const int lower = mapping[limb.lower];
      const int constraint = ((upper == unmapped) || (lower == unmapped)) ? -1 : ikConstraintOf(rig, upper, lower);
      if (constraint >= 0)
      {
         const double rigLength = boneWorldLength(rig, world, upper) + boneWorldLength(rig, world, lower);
         const Vec2 restReach = world.origin(rig.ikConstraints[constraint].target) - world.origin(upper);
         plan.ikLimbs.push_back({constraint, limb.upper, limb.lower, rigLength, personLimbLength(plan.measures, limb.upper), restReach});
         plan.movedBones.push_back(rig.ikConstraints[constraint].target);
         plan.ikConstraints.push_back(constraint);
         continue;
      }
      for (const int bone : {upper, lower})
      {
         if ((bone != unmapped) && (rig.ikConstraintContaining(bone) < 0))
         {
            plan.turnedBones.push_back(bone);
         }
      }
   }
}

// Hands and fingers turn like the bones of an arm without IK; bones an IK constraint places are left to it.
void planHands(const Rig& rig, const BodyMapping& mapping, RetargetPlan& plan)
{
   for (int i = static_cast<int>(BodyPart::LeftHand); i < bodyPartCount; ++i)
   {
      const int bone = mapping.bones[i];
      if ((bone != unmapped) && !rig.isIkTarget(bone) && (rig.ikConstraintContaining(bone) < 0))
      {
         plan.turnedBones.push_back(bone);
         plan.turnedHandParts.push_back(static_cast<BodyPart>(i));
      }
   }
}

// A video direction (y down) as a rig direction (y up), mirrored when the plan says so.
Vec2 toRigDirection(const RetargetPlan& plan, Vec2 video)
{
   return {plan.isMirrored ? -video.x : video.x, -video.y};
}

// True if the joint has a place in this frame: seen there, or filled in from the frames around
// it because the tracker saw it elsewhere in the clip.
bool isJointPlaced(const RetargetPlan& plan, const BodyFrame& body, Joint joint)
{
   return isJointSeen(body, joint) || plan.isSeenInClip[static_cast<size_t>(joint)];
}

// Fingers are left out: a hand tracker loses them often and briefly, and a finger it lost keeps
// its pose rather than following a guess.
void findSeenJoints(const BodyTrack& track, RetargetPlan& plan)
{
   for (const BodyFrame& body : track.frames)
   {
      for (int joint = 0; joint < bodyJointCount; ++joint)
      {
         plan.isSeenInClip[static_cast<size_t>(joint)] =
            plan.isSeenInClip[static_cast<size_t>(joint)] || isJointSeen(body, static_cast<Joint>(joint));
      }
   }
}

// `point`, or the nearest point at the same height that lies within `reach` of `root` (along the
// line to `root` when none does).
Vec2 withinReach(Vec2 root, Vec2 point, double reach)
{
   const Vec2 offset = point - root;
   if (lengthOf(offset) <= reach)
   {
      return point;
   }
   if (std::abs(offset.y) < reach)
   {
      const double across = std::sqrt((reach * reach) - (offset.y * offset.y));
      return root + Vec2{(offset.x < 0) ? -across : across, offset.y};
   }
   return root + offset * (reach / lengthOf(offset));
}

Vec2 partDirection(const RetargetPlan& plan, const BodyFrame& body, BodyPart part)
{
   const BodyPartInfo& info = bodyPartInfo(part);
   return toRigDirection(plan, jointPosition(body, info.to) - jointPosition(body, info.from));
}

Vec2 rotated(Vec2 v, double degrees)
{
   const double r = degreesToRadians(degrees);
   return {v.x * std::cos(r) - v.y * std::sin(r), v.x * std::sin(r) + v.y * std::cos(r)};
}

void turnPart(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, BodyPart part, Pose& pose)
{
   const int bone = plan.mapping[part];
   const BodyPartInfo& info = bodyPartInfo(part);
   if ((bone == unmapped) || !isJointPlaced(plan, body, info.from) || !isJointPlaced(plan, body, info.to))
   {
      return;
   }
   const Vec2 direction = rotated(partDirection(plan, body, part), plan.restOffsets[static_cast<size_t>(part)]);
   if (lengthOf(direction) <= 0)
   {
      return;
   }
   const Vec2 origin = solveWorld(rig, pose).origin(bone);
   aimBone(rig, pose, bone, origin + direction * (aimDistance / lengthOf(direction)));
}

void placeHips(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, double seconds, Pose& pose)
{
   const int hips = plan.mapping[BodyPart::Hips];
   if (hips == unmapped)
   {
      return;
   }
   const Vec2 hip = jointPosition(body, Joint::HipCentre);
   double travel = hip.x - plan.travelStart;
   if (!plan.keepsTravel)
   {
      travel -= plan.travelSlope * (seconds - plan.travelStartSeconds);
   }
   const double side = (plan.isMirrored ? -1.0 : 1.0) * travel * plan.scale;
   const double height = plan.rigAnkleHeight + (plan.measures.ankleFloor - hip.y) * plan.scale;
   const Vec2 target{plan.hipsSetupWorld.x + side, height + plan.hipJointOffset.y};
   moveBoneTo(rig, pose, hips, target);
}

// Places the hand or foot through the IK target and bends the elbow or knee to the same side.
// The setup pose counts as standing with arms and legs hanging: the target moves from where the
// drawing has it by as much as the person's hand or foot moves away from hanging straight down.
// A drawing that sets its near and far legs apart for depth keeps that stance as far as the limb
// reaches: a far leg drawn standing back cannot also swing back as far as the person's, so its
// target comes in towards the hip, at the same height. The hand or foot always reaches its target.
void placeIkLimb(const Rig& rig, const RetargetPlan& plan, const IkLimb& limb, const BodyFrame& body, Pose& pose)
{
   const BodyPartInfo& upper = bodyPartInfo(limb.upper);
   const BodyPartInfo& lower = bodyPartInfo(limb.lower);
   if (!isJointPlaced(plan, body, upper.from) || !isJointPlaced(plan, body, lower.to) || (limb.personLength <= 0))
   {
      return;
   }
   const IkConstraintData& ik = rig.ikConstraints[limb.constraint];
   const double factor = limb.rigLength / limb.personLength;
   const Vec2 reach = toRigDirection(plan, jointPosition(body, lower.to) - jointPosition(body, upper.from)) * factor;
   const Vec2 hanging{0, -limb.rigLength};
   const Vec2 root = solveWorld(rig, pose).origin(ik.bones[0]);
   moveBoneTo(rig, pose, ik.target, withinReach(root, root + limb.restReach + (reach - hanging), limb.rigLength * reachableShare));

   const Vec2 bend = toRigDirection(plan, jointPosition(body, upper.to) - jointPosition(body, upper.from));
   const double sine = (reach.x * bend.y - reach.y * bend.x) / std::max(lengthOf(reach) * lengthOf(bend), 1e-9);
   if (isJointSeen(body, upper.to) && (std::abs(sine) >= clearBend))
   {
      // A joint on the right-hand side of the reach line is Spine's positive bend.
      pose.ik[limb.constraint].bendPositive = sine < 0;
   }
}
}  // namespace

NearSide nearSideOf(const BodyMeasures& measures)
{
   // Facing right, a person shows the camera their left side.
   return (measures.facing >= 0) ? NearSide::Left : NearSide::Right;
}

RetargetPlan planRetarget(const Rig& rig, const BodyMapping& mapping, const BodyTrack& track, const RetargetSettings& settings)
{
   const BodyTrack scene = inScene(track);
   RetargetPlan plan;
   plan.mapping = mapping;
   plan.measures = measureBody(scene);
   plan.isMirrored = decideMirror(settings.facing, plan.measures, settings.rigFacesRight);
   plan.keepsTravel = settings.keepsTravel;
   plan.rigFacesRight = settings.rigFacesRight;
   plan.startSeconds = settings.startSeconds;
   plan.endSeconds = std::max(settings.endSeconds, settings.startSeconds);
   const WorldPose world = solveWorld(rig, setupPose(rig));
   double rigLeg = 0;
   measureRig(rig, mapping, world, plan, rigLeg);
   chooseScale(rig, mapping, world, rigLeg, plan);
   measureTravel(scene, settings, plan);
   findSeenJoints(scene, plan);
   for (int i = 0; i < bodyPartCount; ++i)
   {
      const int bone = mapping.bones[i];
      const RestDirection rest = bodyPartInfo(static_cast<BodyPart>(i)).rest;
      if ((bone != unmapped) && (rest != RestDirection::AlongBone))
      {
         plan.restOffsets[i] = wrapDegrees(boneWorldAngle(world, bone) - restDegrees(rest, settings.rigFacesRight));
      }
   }
   if (mapping[BodyPart::Hips] != unmapped)
   {
      plan.movedBones.push_back(mapping[BodyPart::Hips]);
   }
   for (const BodyPart part : {BodyPart::Torso, BodyPart::Head})
   {
      if ((mapping[part] != unmapped) && (mapping[part] != mapping[BodyPart::Hips]))
      {
         plan.turnedBones.push_back(mapping[part]);
      }
   }
   planLimbs(rig, mapping, world, plan);
   for (const BodyPart foot : feet)
   {
      if (mapping[foot] != unmapped)
      {
         plan.turnedBones.push_back(mapping[foot]);
      }
   }
   if (hasFingers(track))
   {
      planHands(rig, mapping, plan);
   }
   return plan;
}

Pose retargetPose(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, double seconds, const Pose& previous)
{
   Pose base = setupPose(rig);
   for (size_t i = 0; (i < base.ik.size()) && (i < previous.ik.size()); ++i)
   {
      base.ik[i].bendPositive = previous.ik[i].bendPositive;
   }
   return retargetOnto(rig, plan, body, seconds, std::move(base));
}

Pose retargetOnto(const Rig& rig, const RetargetPlan& plan, const BodyFrame& body, double seconds, Pose base)
{
   Pose pose = std::move(base);
   placeHips(rig, plan, body, seconds, pose);
   if (plan.mapping[BodyPart::Torso] != plan.mapping[BodyPart::Hips])
   {
      turnPart(rig, plan, body, BodyPart::Torso, pose);
   }
   turnPart(rig, plan, body, BodyPart::Head, pose);
   for (const IkLimb& limb : plan.ikLimbs)
   {
      placeIkLimb(rig, plan, limb, body, pose);
   }
   for (const Limb& limb : limbs)
   {
      for (const BodyPart part : {limb.upper, limb.lower})
      {
         if (std::ranges::find(plan.turnedBones, plan.mapping[part]) != plan.turnedBones.end())
         {
            turnPart(rig, plan, body, part, pose);
         }
      }
   }
   for (const BodyPart foot : feet)
   {
      turnPart(rig, plan, body, foot, pose);
   }
   // hands before fingers, and each finger from the palm out: a part turns after its parent
   for (const BodyPart part : plan.turnedHandParts)
   {
      turnPart(rig, plan, body, part, pose);
   }
   return pose;
}
