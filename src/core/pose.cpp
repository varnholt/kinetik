#include "core/pose.h"

#include <tinyik/tinyik.hpp>

#include <algorithm>
#include <array>

#include "core/path_constraint.h"

namespace
{
constexpr double minimumBoneLength = 1e-3;
constexpr int chainIterations = 32;

Affine localTransform(const BoneLocal& local)
{
   return Affine::fromTransform(local.position, local.rotation, local.scale);
}

// The parent's frame with its scale taken out: same origin, rotation and mirroring, unit axes.
Affine withoutScale(const Affine& m)
{
   const double sx = std::hypot(m.a, m.c);
   if (sx <= 0.0)
   {
      return m;
   }
   Affine r = m;
   r.a = m.a / sx;
   r.c = m.c / sx;
   const double mirror = m.isMirrored() ? -1.0 : 1.0;
   r.b = -r.c * mirror;
   r.d = r.a * mirror;
   return r;
}

// The world transform of bone `i` from its local one and its parent's world transform.
void updateBone(const Rig& rig, const Pose& pose, WorldPose& world, size_t i)
{
   const int parent = rig.bones[i].parent;
   const Affine local = localTransform(pose.bones[i]);
   if (parent < 0)
   {
      world.bones[i] = local;
   }
   else if (rig.bones[i].transform == TransformMode::NoScale)
   {
      // The position still follows the scaled parent; only the frame drops the scale.
      const Affine& p = world.bones[parent];
      Affine frame = withoutScale(p);
      const Vec2 origin = p.apply(pose.bones[i].position);
      frame.tx = 0;
      frame.ty = 0;
      world.bones[i] = frame * Affine::fromTransform({0, 0}, pose.bones[i].rotation, pose.bones[i].scale);
      world.bones[i].tx = origin.x;
      world.bones[i].ty = origin.y;
   }
   else
   {
      world.bones[i] = world.bones[parent] * local;
   }
}

void updateWorld(const Rig& rig, const Pose& pose, WorldPose& world, int fromBone)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      if ((fromBone >= 0) && !rig.isDescendant(static_cast<int>(i), fromBone))
      {
         continue;
      }
      updateBone(rig, pose, world, i);
   }
}

// The rotation change of a bone's own frame that turns world direction `from` into `to`.
// Mirrored parents flip the sense of rotation.
double localRotationDelta(const WorldPose& world, const Rig& rig, int bone, Vec2 from, Vec2 to)
{
   double delta = wrapDegrees(directionDegrees(to) - directionDegrees(from));
   const int parent = rig.bones[bone].parent;
   if (parent >= 0)
   {
      if (world.bones[parent].isMirrored())
      {
         delta = -delta;
      }
   }
   return delta;
}

tinyik::Vec3 toIk(Vec2 v)
{
   return {v.x, v.y, 0.0};
}

Vec2 fromIk(const tinyik::Vec3& v)
{
   return {v.x, v.y};
}

Vec2 leftNormal(Vec2 v)
{
   return {-v.y, v.x};
}

// Spine's stretch and compress: scales `bone` along its length by the part of `wanted / current`
// that `mix` allows, and across too when the constraint is uniform.
void scaleAlongBone(Pose& pose, int bone, double current, double wanted, double mix, bool isUniform)
{
   const double factor = ((wanted / current) - 1.0) * mix + 1.0;
   pose.bones[bone].scale.x *= factor;
   if (isUniform)
   {
      pose.bones[bone].scale.y *= factor;
   }
}

void applyOneBoneIk(const Rig& rig, Pose& pose, WorldPose& world, int bone, Vec2 target, const IkValue& value, bool isUniform)
{
   const Vec2 origin = world.origin(bone);
   const Vec2 axis = world.bones[bone].applyToDirection({1, 0});
   pose.bones[bone].rotation += value.mix * localRotationDelta(world, rig, bone, axis, target - origin);
   updateWorld(rig, pose, world, bone);

   const double length = lengthOf(world.tip(bone, rig.bones[bone].length) - origin);
   const double distance = lengthOf(target - origin);
   const bool shouldScale = (value.compress && (distance < length)) || (value.stretch && (distance > length));
   if (shouldScale && (length > minimumBoneLength))
   {
      scaleAlongBone(pose, bone, length, distance, value.mix, isUniform);
      updateWorld(rig, pose, world, bone);
   }
}

// Spine's softness: within `softness` of full reach the target is pulled back towards the root
// along a smooth curve, so a limb slows down before it locks straight instead of snapping.
Vec2 softenedTarget(Vec2 root, Vec2 target, double reach, double softness)
{
   const double distance = lengthOf(target - root);
   const double overshoot = distance - reach + softness;
   if ((softness <= 0.0) || (overshoot <= 0.0) || (distance < minimumBoneLength))
   {
      return target;
   }
   const double eased = std::min(1.0, overshoot / (softness * 2.0)) - 1.0;
   const double pullBack = (overshoot - softness * (1.0 - eased * eased)) / distance;
   return target - (target - root) * pullBack;
}

void applyTwoBoneIk(const Rig& rig, Pose& pose, WorldPose& world, const IkConstraintData& ik, Vec2 target, const IkValue& value)
{
   const int parentBone = ik.bones[0];
   const int childBone = ik.bones[1];
   const double childLength = std::max(rig.bones[childBone].length, minimumBoneLength);
   const Vec2 root = world.origin(parentBone);
   const Vec2 joint = world.origin(childBone);
   const double first = lengthOf(joint - root);
   const double second = lengthOf(world.tip(childBone, childLength) - joint);
   if ((first < minimumBoneLength) || (second < minimumBoneLength))
   {
      return;
   }
   target = softenedTarget(root, target, first + second, value.softness);

   // A positive bend turns the child counter-clockwise from the parent, which puts the
   // joint on the right-hand side of the root-to-target line.
   const Vec2 reach = target - root;
   const Vec2 side = leftNormal(reach) * (value.bendPositive ? -1.0 : 1.0);
   const Vec2 pole = root + reach * 0.5 + side;
   const auto solved = tinyik::two_bone(toIk(root), toIk(target), toIk(pole), first, second);
   if (!solved)
   {
      return;
   }
   const Vec2 solvedJoint = fromIk(solved->joints[1]);
   const Vec2 solvedTip = fromIk(solved->joints[2]);

   pose.bones[parentBone].rotation += value.mix * localRotationDelta(world, rig, parentBone, joint - root, solvedJoint - root);
   updateWorld(rig, pose, world, parentBone);

   const Vec2 newJoint = world.origin(childBone);
   const Vec2 newTip = world.tip(childBone, childLength);
   pose.bones[childBone].rotation += value.mix * localRotationDelta(world, rig, childBone, newTip - newJoint, solvedTip - newJoint);
   updateWorld(rig, pose, world, childBone);

   // As in Spine, stretching scales the upper bone once the limb is straight; the lower one
   // lies along it then and grows with it.
   const double distance = lengthOf(target - root);
   if (value.stretch && (distance > first + second))
   {
      scaleAlongBone(pose, parentBone, first + second, distance, value.mix, ik.uniform);
      updateWorld(rig, pose, world, parentBone);
   }
}

void applyIkConstraint(const Rig& rig, Pose& pose, WorldPose& world, int constraint)
{
   const IkConstraintData& ik = rig.ikConstraints[constraint];
   const IkValue& value = pose.ik[constraint];
   if ((value.mix <= 0.0) || ik.bones.empty())
   {
      return;
   }
   const Vec2 target = world.origin(ik.target);
   if (ik.bones.size() == 1)
   {
      applyOneBoneIk(rig, pose, world, ik.bones[0], target, value, ik.uniform);
   }
   else
   {
      applyTwoBoneIk(rig, pose, world, ik, target, value);
   }
}

// The local transform that gives `bone` the world transform it has now, below its parent's.
// Spine keeps shear here too; without it the result is exact for bones that are not sheared.
BoneLocal localFromWorld(const Rig& rig, const WorldPose& world, int bone)
{
   const Affine& own = world.bones[bone];
   const int parent = rig.bones[bone].parent;
   Affine local = own;
   if (parent >= 0)
   {
      const Affine& p = world.bones[parent];
      const Affine frame = (rig.bones[bone].transform == TransformMode::NoScale) ? withoutScale(p) : p;
      local = frame.inverse() * own;
      const Vec2 position = p.inverse().apply({own.tx, own.ty});
      local.tx = position.x;
      local.ty = position.y;
   }
   const double scaleX = std::hypot(local.a, local.c);
   const double scaleY = (scaleX > 0.0) ? (local.determinant() / scaleX) : std::hypot(local.b, local.d);
   return {{local.tx, local.ty}, radiansToDegrees(std::atan2(local.c, local.a)), {scaleX, scaleY}};
}

// Recomputes the world transforms of the bones below `fixed`; those keep the ones they have.
void updateBelow(const Rig& rig, const Pose& pose, WorldPose& world, const std::vector<int>& fixed)
{
   std::vector<bool> isMoved(rig.bones.size(), false);
   for (int bone : fixed)
   {
      isMoved[bone] = true;
   }
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int parent = rig.bones[i].parent;
      const bool isFixed = std::ranges::find(fixed, static_cast<int>(i)) != fixed.end();
      if ((parent >= 0) && isMoved[parent] && !isFixed)
      {
         updateBone(rig, pose, world, i);
         isMoved[i] = true;
      }
   }
}

// The path the constraint's slot shows in this pose, or null.
const PathAttachment* shownPath(const Rig& rig, const Pose& pose, int slot)
{
   if ((slot < 0) || (slot >= static_cast<int>(pose.attachments.size())) || !pose.attachments[slot])
   {
      return nullptr;
   }
   return rig.findPath(slot, *pose.attachments[slot]);
}

void applyPathConstraint(const Rig& rig, Pose& pose, WorldPose& world, int constraint)
{
   const PathConstraintData& data = rig.pathConstraints[constraint];
   const PathAttachment* path = shownPath(rig, pose, data.target);
   if (path == nullptr)
   {
      return;
   }
   const int slotBone = rig.slots[data.target].bone;
   const PathValue& value = (constraint < static_cast<int>(pose.paths.size())) ? pose.paths[constraint] : data.setup;
   const std::vector<Vec2> vertices = pathWorldVertices(*path, world.bones, slotBone);
   const std::vector<Affine> placed = solvePathConstraint(rig, data, value, *path, vertices, world.bones, slotBone);
   for (size_t i = 0; i < data.bones.size(); ++i)
   {
      world.bones[data.bones[i]] = placed[i];
   }
   for (int bone : data.bones)
   {
      pose.bones[bone] = localFromWorld(rig, world, bone);
   }
   updateBelow(rig, pose, world, data.bones);
}

// Runs FK and all constraints; `pose` receives the constrained local transforms.
WorldPose solveInPlace(const Rig& rig, Pose& pose)
{
   WorldPose world;
   world.bones.resize(rig.bones.size());
   updateWorld(rig, pose, world, -1);
   for (const ConstraintStep& step : rig.constraintSolveOrder())
   {
      if (step.kind == ConstraintStep::Kind::Ik)
      {
         applyIkConstraint(rig, pose, world, step.index);
      }
      else
      {
         applyPathConstraint(rig, pose, world, step.index);
      }
   }
   return world;
}
}  // namespace

Pose setupPose(const Rig& rig)
{
   Pose pose;
   for (const BoneData& bone : rig.bones)
   {
      pose.bones.push_back({bone.position, bone.rotation, bone.scale});
   }
   for (const SlotData& slot : rig.slots)
   {
      pose.attachments.push_back(slot.setupAttachment);
      pose.colors.push_back(slot.color);
   }
   pose.drawOrder = setupDrawOrder(static_cast<int>(rig.slots.size()));
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      pose.ik.push_back(ik.setup);
   }
   for (const PathConstraintData& path : rig.pathConstraints)
   {
      pose.paths.push_back(path.setup);
   }
   return pose;
}

namespace
{
void samplePathTimelines(const PathTimelines& timelines, double frame, PathValue& value)
{
   if (const auto position = sampleKeys(timelines.position, frame))
   {
      value.position = *position;
   }
   if (const auto spacing = sampleKeys(timelines.spacing, frame))
   {
      value.spacing = *spacing;
   }
   if (const auto mix = sampleKeys(timelines.mix, frame))
   {
      value.mix = *mix;
   }
}
}  // namespace

Pose samplePose(const Rig& rig, const Animation& animation, double frame)
{
   Pose pose = setupPose(rig);
   for (const auto& [bone, timelines] : animation.bones)
   {
      if (bone >= static_cast<int>(pose.bones.size()))
      {
         continue;
      }
      BoneLocal& local = pose.bones[bone];
      const BoneData& setup = rig.bones[bone];
      if (const auto r = sampleKeys(timelines.rotate, frame))
      {
         local.rotation = setup.rotation + *r;
      }
      if (const auto t = sampleKeys(timelines.translate, frame))
      {
         local.position = setup.position + *t;
      }
      if (const auto s = sampleKeys(timelines.scale, frame))
      {
         local.scale = {setup.scale.x * s->x, setup.scale.y * s->y};
      }
   }
   for (const auto& [slot, keys] : animation.attachments)
   {
      if (const auto name = sampleKeys(keys, std::floor(frame)); name && (slot < static_cast<int>(pose.attachments.size())))
      {
         pose.attachments[slot] = *name;
      }
   }
   for (const auto& [constraint, keys] : animation.ik)
   {
      if (const auto value = sampleKeys(keys, frame); value && (constraint < static_cast<int>(pose.ik.size())))
      {
         pose.ik[constraint] = *value;
      }
   }
   for (const auto& [constraint, timelines] : animation.paths)
   {
      if (constraint < static_cast<int>(pose.paths.size()))
      {
         samplePathTimelines(timelines, frame, pose.paths[constraint]);
      }
   }
   for (const auto& [slot, keys] : animation.colors)
   {
      if (const auto color = sampleKeys(keys, frame); color && (slot < static_cast<int>(pose.colors.size())))
      {
         pose.colors[slot] = *color;
      }
   }
   if (const auto order = sampleKeys(animation.drawOrder, std::floor(frame)))
   {
      pose.drawOrder = completeDrawOrder(*order, static_cast<int>(rig.slots.size()));
   }
   for (const auto& [target, keys] : animation.deforms)
   {
      if (const auto offsets = sampleKeys(keys, frame))
      {
         pose.deforms[target] = *offsets;
      }
   }
   return pose;
}

WorldPose solveWorld(const Rig& rig, const Pose& pose)
{
   Pose working = pose;
   return solveInPlace(rig, working);
}

Pose bakeIk(const Rig& rig, const Pose& pose)
{
   Pose working = pose;
   solveInPlace(rig, working);
   return working;
}

WorldPose solveAndBakeIk(const Rig& rig, Pose& pose)
{
   return solveInPlace(rig, pose);
}

void updateWorldBelow(const Rig& rig, const Pose& pose, WorldPose& world, int bone)
{
   updateWorld(rig, pose, world, bone);
}

void reachWithChain(const Rig& rig, Pose& pose, int bone, int chainLength, Vec2 target)
{
   std::vector<int> chain;
   for (int b = bone; (b >= 0) && (static_cast<int>(chain.size()) < chainLength); b = rig.bones[b].parent)
   {
      chain.insert(chain.begin(), b);
   }
   if (chain.size() == 1)
   {
      aimBone(rig, pose, bone, target);
      return;
   }

   WorldPose world = solveWorld(rig, pose);
   const double tipLength = std::max(rig.bones[bone].length, minimumBoneLength);
   std::vector<tinyik::Vec3> joints;
   for (int b : chain)
   {
      joints.push_back(toIk(world.origin(b)));
   }
   joints.push_back(toIk(world.tip(bone, tipLength)));

   std::vector<double> lengths;
   for (size_t i = 0; i + 1 < joints.size(); ++i)
   {
      lengths.push_back(std::max(tinyik::length(joints[i + 1] - joints[i]), minimumBoneLength));
   }
   tinyik::Options options;
   options.max_iterations = chainIterations;
   options.pole = {0, 0, 1};
   if (!tinyik::fabrik(joints, lengths, toIk(target), options))
   {
      return;
   }

   // Turn each bone, top down, so its next joint lands on the solved position.
   for (size_t i = 0; i < chain.size(); ++i)
   {
      const int b = chain[i];
      world = solveWorld(rig, pose);
      const Vec2 origin = world.origin(b);
      const Vec2 current = (i + 1 < chain.size()) ? world.origin(chain[i + 1]) : world.tip(bone, tipLength);
      pose.bones[b].rotation += localRotationDelta(world, rig, b, current - origin, fromIk(joints[i + 1]) - origin);
   }
}

void aimBone(const Rig& rig, Pose& pose, int bone, Vec2 target)
{
   const WorldPose world = solveWorld(rig, pose);
   const Vec2 origin = world.origin(bone);
   const Vec2 axis = world.bones[bone].applyToDirection({1, 0});
   if (lengthOf(target - origin) < minimumBoneLength)
   {
      return;
   }
   pose.bones[bone].rotation += localRotationDelta(world, rig, bone, axis, target - origin);
}

void moveBoneTo(const Rig& rig, Pose& pose, int bone, Vec2 target)
{
   const WorldPose world = solveWorld(rig, pose);
   const int parent = rig.bones[bone].parent;
   const Vec2 local = (parent < 0) ? target : world.bones[parent].inverse().apply(target);
   pose.bones[bone].position = local;
}

Pose blendPoses(const Pose& a, const Pose& b, double t)
{
   Pose result = a;
   for (size_t i = 0; (i < result.bones.size()) && (i < b.bones.size()); ++i)
   {
      result.bones[i].position = interpolate(a.bones[i].position, b.bones[i].position, t);
      result.bones[i].rotation = a.bones[i].rotation + wrapDegrees(b.bones[i].rotation - a.bones[i].rotation) * t;
      result.bones[i].scale = interpolate(a.bones[i].scale, b.bones[i].scale, t);
   }
   for (size_t i = 0; (i < result.ik.size()) && (i < b.ik.size()); ++i)
   {
      result.ik[i] = interpolate(a.ik[i], b.ik[i], t);
   }
   for (size_t i = 0; (i < result.paths.size()) && (i < b.paths.size()); ++i)
   {
      result.paths[i] = interpolate(a.paths[i], b.paths[i], t);
   }
   for (size_t i = 0; (i < result.colors.size()) && (i < b.colors.size()); ++i)
   {
      result.colors[i] = interpolate(a.colors[i], b.colors[i], t);
   }
   result.deforms = blendDeforms(a.deforms, b.deforms, t);
   if (t >= 0.5)
   {
      result.attachments = b.attachments;
      result.drawOrder = b.drawOrder;
      for (size_t i = 0; (i < result.ik.size()) && (i < b.ik.size()); ++i)
      {
         result.ik[i].bendPositive = b.ik[i].bendPositive;
         result.ik[i].compress = b.ik[i].compress;
         result.ik[i].stretch = b.ik[i].stretch;
      }
   }
   return result;
}

std::map<DeformTarget, VertexOffsets>
blendDeforms(const std::map<DeformTarget, VertexOffsets>& a, const std::map<DeformTarget, VertexOffsets>& b, double t)
{
   std::map<DeformTarget, VertexOffsets> result;
   for (const auto& [target, offsets] : a)
   {
      const auto other = b.find(target);
      result[target] = interpolate(offsets, (other != b.end()) ? other->second : VertexOffsets{}, t);
   }
   for (const auto& [target, offsets] : b)
   {
      if (!a.contains(target))
      {
         result[target] = interpolate(VertexOffsets{}, offsets, t);
      }
   }
   return result;
}
