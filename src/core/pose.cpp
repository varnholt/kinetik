#include "core/pose.h"

#include <tinyik/tinyik.hpp>

#include <algorithm>
#include <array>

#include "core/path_attachments.h"
#include "core/path_constraint.h"
#include "core/slider.h"
#include "core/transform_constraint.h"

namespace
{
constexpr double minimumBoneLength = 1e-3;
constexpr int chainIterations = 32;
// Spine's width of a bone that keeps its volume: below this length factor it follows a line.
constexpr double strongShortening = 0.7;
constexpr double shortenedWidthBase = 0.25;
constexpr double shortenedWidthSlope = 0.642857;
// Spine's limit below which the two scales of a bone count as the same.
constexpr double evenScaleTolerance = 1e-4;

// The world transform of a root bone's parent: the rig's own space.
const Affine rigSpace{};

const Affine& parentWorld(const Rig& rig, const WorldPose& world, int bone)
{
   const int parent = rig.bones[bone].parent;
   return (parent < 0) ? rigSpace : world.bones[parent];
}

// The world transform of bone `i` from its local one and its parent's world transform.
void updateBone(const Rig& rig, const Pose& pose, WorldPose& world, size_t i)
{
   const int bone = static_cast<int>(i);
   world.bones[i] = boneWorld(rig.bones[i].transform, parentWorld(rig, world, bone), pose.bones[i]);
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
   const double delta = wrapDegrees(directionDegrees(to) - directionDegrees(from));
   const bool isTurnedBack = inheritsReflection(rig.bones[bone].transform) && parentWorld(rig, world, bone).isMirrored();
   return isTurnedBack ? -delta : delta;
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
// that `mix` allows, and across as `width` says.
void scaleAlongBone(Pose& pose, int bone, double current, double wanted, double mix, WidthMode width)
{
   const double factor = ((wanted / current) - 1.0) * mix + 1.0;
   pose.bones[bone].scale.x *= factor;
   if (width == WidthMode::Uniform)
   {
      pose.bones[bone].scale.y *= factor;
   }
   else if (width == WidthMode::Volume)
   {
      // As in the runtimes, a strongly shortened bone widens less than its volume asks for.
      pose.bones[bone].scale.y /= (factor < strongShortening) ? (shortenedWidthBase + shortenedWidthSlope * factor) : factor;
   }
}

void applyOneBoneIk(const Rig& rig, Pose& pose, WorldPose& world, int bone, Vec2 target, const IkValue& value, WidthMode width)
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
      scaleAlongBone(pose, bone, length, distance, value.mix, width);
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

// The space a two-bone IK is solved in. The Spine runtimes solve it in the local space of the
// upper bone's parent, where the upper bone's turn is its own local rotation. That matters when
// the parent squashes or shears (a hip that squashes the leg): seen from the world, the bones'
// lengths and angles change with their direction. Below a parent without such a distortion, the
// world is the same space and is used, as it handles mirrored parents and every transform mode.
struct ChainSpace
{
   Affine toChain;    // from the world
   Affine fromChain;  // into the world
   bool isParentSpace = false;
};

bool isUndistorted(const Affine& m)
{
   const double x = lengthOf(m.applyToDirection({1, 0}));
   const double y = lengthOf(m.applyToDirection({0, 1}));
   const double lean = (m.a * m.b) + (m.c * m.d);
   return (std::abs(x - y) <= evenScaleTolerance * std::max(x, y)) && (std::abs(lean) <= evenScaleTolerance * x * y);
}

ChainSpace chainSpace(const Rig& rig, const WorldPose& world, int parentBone)
{
   const Affine& parent = parentWorld(rig, world, parentBone);
   if ((rig.bones[parentBone].transform != TransformMode::Normal) || isUndistorted(parent))
   {
      return {};
   }
   return {parent.inverse(), parent, true};
}

// Turns the upper bone so that `from` (seen from its root, in the chain space) points along `to`.
void turnUpperBone(const Rig& rig, Pose& pose, WorldPose& world, const ChainSpace& space, int bone, Vec2 from, Vec2 to, double mix)
{
   const double turn =
      space.isParentSpace ? wrapDegrees(directionDegrees(to) - directionDegrees(from)) : localRotationDelta(world, rig, bone, from, to);
   pose.bones[bone].rotation += mix * turn;
   updateWorld(rig, pose, world, bone);
}

// Turns the lower bone so its x axis points along the world direction `wanted`. The turn is
// measured in the upper bone's own frame, where it is the lower bone's local rotation also when
// the upper bone is scaled unevenly.
void turnLowerBone(const Rig& rig, Pose& pose, WorldPose& world, int parentBone, int childBone, Vec2 wanted, double mix)
{
   const Affine toParent = world.bones[parentBone].inverse();
   const Vec2 current = world.bones[childBone].applyToDirection({1, 0});
   const double turn =
      wrapDegrees(directionDegrees(toParent.applyToDirection(wanted)) - directionDegrees(toParent.applyToDirection(current)));
   pose.bones[childBone].rotation += mix * turn;
   updateWorld(rig, pose, world, childBone);
}

// How the Spine runtimes picture the lower bone of a two-bone IK: it takes the upper bone's
// scale, whatever it really inherits. Its tip then lies on an ellipse around the joint, with
// these half axes along and across the upper bone (circle when the upper bone scales evenly).
struct AssumedChild
{
   double along = 0;
   double across = 0;
};

AssumedChild assumedChild(const Rig& rig, const Pose& pose, const Affine& upperBone, int childBone)
{
   const double ownLength = std::max(rig.bones[childBone].length, minimumBoneLength) * std::abs(pose.bones[childBone].scale.x);
   return {ownLength * lengthOf(upperBone.applyToDirection({1, 0})), ownLength * lengthOf(upperBone.applyToDirection({0, 1}))};
}

bool isEvenlyScaled(const BoneLocal& bone)
{
   return std::abs(std::abs(bone.scale.x) - std::abs(bone.scale.y)) <= evenScaleTolerance;
}

// The point of an ellipse around (`first`, 0) with half axes `along` and `across` at distance
// `distance` from the origin, on its upper half; if none is, the nearest or the farthest point,
// whichever distance `distance` is closer to (in squares, as the runtimes compare). Returns the
// point and the ellipse's angle there.
struct EllipsePoint
{
   Vec2 point;
   double angle = 0;  // radians, 0 = straight on along the upper bone
};

EllipsePoint pointOnEllipse(double first, double along, double across, double distance)
{
   const auto at = [&](double angle) { return EllipsePoint{{first + along * std::cos(angle), across * std::sin(angle)}, angle}; };
   const double dd = distance * distance;
   const double aa = along * along;
   const double bb = across * across;

   // Circle x^2 + y^2 = dd meets the ellipse where (bb - aa) x^2 - 2 bb first x + bb first^2 + aa dd - aa bb = 0.
   const double c2 = bb - aa;
   const double c1 = -2.0 * bb * first;
   const double c0 = bb * first * first + aa * dd - aa * bb;
   const double discriminant = c1 * c1 - 4.0 * c2 * c0;
   if (discriminant >= 0.0)
   {
      // The smaller root in size, computed without cancellation.
      const double q = -0.5 * (c1 + std::copysign(std::sqrt(discriminant), c1));
      const double x = (std::abs(c2) > minimumBoneLength)
                          ? std::min({q / c2, c0 / q}, [](double l, double r) { return std::abs(l) < std::abs(r); })
                          : c0 / q;
      if (x * x <= dd)
      {
         const double y = std::sqrt(dd - x * x);
         return {{x, y}, std::atan2(y / across, (x - first) / along)};
      }
   }

   EllipsePoint nearest = at(std::numbers::pi);
   EllipsePoint farthest = at(0.0);
   const auto squared = [](const EllipsePoint& p) { return p.point.x * p.point.x + p.point.y * p.point.y; };
   // Where the distance turns between the two ends, if the ellipse is tall enough to have such a place.
   const double turn = along * first / c2;
   if ((std::abs(c2) > minimumBoneLength) && (std::abs(turn) <= 1.0))
   {
      const EllipsePoint between = at(std::acos(turn));
      nearest = (squared(between) < squared(nearest)) ? between : nearest;
      farthest = (squared(between) > squared(farthest)) ? between : farthest;
   }
   return (dd <= (squared(nearest) + squared(farthest)) * 0.5) ? nearest : farthest;
}

// Solves a two-bone IK whose upper bone is scaled unevenly, as the Spine runtimes do: the lower
// bone is taken to be squashed by the upper bone too (see AssumedChild), and when the target is
// out of reach of that ellipse the limb takes its nearest or farthest pose. This is what a game
// shows, so the editor shows it too, even where the real lower bone could reach.
void applyUnevenTwoBoneIk(const Rig& rig, Pose& pose, WorldPose& world, const IkConstraintData& ik, Vec2 target, const IkValue& value)
{
   const int parentBone = ik.bones[0];
   const int childBone = ik.bones[1];
   const ChainSpace space = chainSpace(rig, world, parentBone);
   const Affine upper = space.toChain * world.bones[parentBone];
   const Vec2 root = space.toChain.apply(world.origin(parentBone));
   const Vec2 axis = upper.applyToDirection({1, 0});
   const double axisLength = lengthOf(axis);
   // The runtimes put the joint on the upper bone's axis here, ignoring an offset across it.
   const double first = std::abs(pose.bones[childBone].position.x) * axisLength;
   const AssumedChild child = assumedChild(rig, pose, upper, childBone);
   if ((first < minimumBoneLength) || (child.along < minimumBoneLength) || (child.across < minimumBoneLength))
   {
      return;
   }
   const Vec2 goal = softenedTarget(root, space.toChain.apply(target), first + child.along, value.softness);

   const EllipsePoint solved = pointOnEllipse(first, child.along, child.across, lengthOf(goal - root));
   const double bend = value.bendPositive ? 1.0 : -1.0;
   const Vec2 along = axis * (1.0 / axisLength);
   const Vec2 tip = along * solved.point.x + leftNormal(along) * (solved.point.y * bend);
   turnUpperBone(rig, pose, world, space, parentBone, tip, goal - root, value.mix);

   // The lower bone turns by the ellipse's angle within the upper bone's frame.
   const Vec2 turnedAlong = (space.toChain * world.bones[parentBone]).applyToDirection({1, 0}) * (1.0 / axisLength);
   const Vec2 wanted =
      turnedAlong * (child.along * std::cos(solved.angle)) + leftNormal(turnedAlong) * (child.across * std::sin(solved.angle) * bend);
   turnLowerBone(rig, pose, world, parentBone, childBone, space.fromChain.applyToDirection(wanted), value.mix);
}

void applyTwoBoneIk(const Rig& rig, Pose& pose, WorldPose& world, const IkConstraintData& ik, Vec2 target, const IkValue& value)
{
   const int parentBone = ik.bones[0];
   const int childBone = ik.bones[1];
   if (!isEvenlyScaled(pose.bones[parentBone]))
   {
      applyUnevenTwoBoneIk(rig, pose, world, ik, target, value);
      return;
   }
   const ChainSpace space = chainSpace(rig, world, parentBone);
   const double childLength = std::max(rig.bones[childBone].length, minimumBoneLength);
   const Vec2 root = space.toChain.apply(world.origin(parentBone));
   const Vec2 joint = space.toChain.apply(world.origin(childBone));
   const double first = lengthOf(joint - root);
   // As in the runtimes, the lower bone counts as scaled like the upper one, also when it does
   // not inherit scale.
   const double second = assumedChild(rig, pose, space.toChain * world.bones[parentBone], childBone).along;
   if ((first < minimumBoneLength) || (second < minimumBoneLength))
   {
      return;
   }
   const Vec2 goal = softenedTarget(root, space.toChain.apply(target), first + second, value.softness);

   // A positive bend turns the child counter-clockwise from the parent, which puts the
   // joint on the right-hand side of the root-to-target line.
   const Vec2 reach = goal - root;
   const Vec2 side = leftNormal(reach) * (value.bendPositive ? -1.0 : 1.0);
   const Vec2 pole = root + reach * 0.5 + side;
   const auto solved = tinyik::two_bone(toIk(root), toIk(goal), toIk(pole), first, second);
   if (!solved)
   {
      return;
   }
   const Vec2 solvedJoint = fromIk(solved->joints[1]);
   const Vec2 solvedTip = fromIk(solved->joints[2]);
   turnUpperBone(rig, pose, world, space, parentBone, joint - root, solvedJoint - root, value.mix);

   const Vec2 newJoint = world.origin(childBone);
   const Vec2 wanted = space.fromChain.apply(solvedTip) - newJoint;
   if (space.isParentSpace)
   {
      turnLowerBone(rig, pose, world, parentBone, childBone, wanted, value.mix);
   }
   else
   {
      const Vec2 newTip = world.tip(childBone, childLength);
      pose.bones[childBone].rotation += value.mix * localRotationDelta(world, rig, childBone, newTip - newJoint, wanted);
      updateWorld(rig, pose, world, childBone);
   }

   // As in Spine, stretching scales the upper bone once the limb is straight; the lower one
   // lies along it then and grows with it.
   const double distance = lengthOf(goal - root);
   if (value.stretch && (distance > first + second))
   {
      scaleAlongBone(pose, parentBone, first + second, distance, value.mix, ik.width);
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
      applyOneBoneIk(rig, pose, world, ik.bones[0], target, value, ik.width);
   }
   else
   {
      applyTwoBoneIk(rig, pose, world, ik, target, value);
   }
}

// The local transform that gives `bone` the world transform it has now, below its parent's.
BoneLocal localFromWorld(const Rig& rig, const WorldPose& world, int bone)
{
   return boneLocalFromWorld(rig.bones[bone].transform, parentWorld(rig, world, bone), world.bones[bone]);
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

void applyPathConstraint(const Rig& rig, Pose& pose, WorldPose& world, int constraint, int skin)
{
   const PathConstraintData& data = rig.pathConstraints[constraint];
   const PathAttachment* path = shownPath(rig, pose, data.target, skin);
   if (path == nullptr)
   {
      return;
   }
   const int slotBone = rig.slots[data.target].bone;
   const PathValue& value = (constraint < static_cast<int>(pose.paths.size())) ? pose.paths[constraint] : data.setup;
   const std::vector<Vec2> vertices = shownPathVertices(rig, pose, world, data.target, skin, *path);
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

// The mixes of transform constraint `constraint` in this pose: its keys, else its setup.
const TransformMix& transformMix(const Rig& rig, const Pose& pose, int constraint)
{
   return (constraint < static_cast<int>(pose.transforms.size())) ? pose.transforms[constraint]
                                                                  : rig.transformConstraints[constraint].setup;
}

void applyTransformConstraint(const Rig& rig, Pose& pose, WorldPose& world, int constraint)
{
   const TransformConstraintData& data = rig.transformConstraints[constraint];
   const TransformMix& mix = transformMix(rig, pose, constraint);
   if (isOff(mix))
   {
      return;
   }
   for (int bone : data.bones)
   {
      const Affine& target = world.bones[data.target];
      if (data.isLocal)
      {
         pose.bones[bone] = data.mappings.empty() ? constrainedLocal(data, mix, pose.bones[data.target], pose.bones[bone])
                                                  : mappedLocal(data, mix, target, pose.bones[data.target], pose.bones[bone]);
         world.bones[bone] = boneWorld(rig.bones[bone].transform, parentWorld(rig, world, bone), pose.bones[bone]);
      }
      else
      {
         world.bones[bone] = data.mappings.empty() ? constrainedWorld(data, mix, target, world.bones[bone])
                                                   : mappedWorld(data, mix, target, pose.bones[data.target], world.bones[bone]);
         pose.bones[bone] = localFromWorld(rig, world, bone);
      }
   }
   updateBelow(rig, pose, world, data.bones);
}

// Lets a slider's animation move the bones; a bone that drives the slider sets its frame.
void applySlider(const Rig& rig, Pose& pose, WorldPose& world, int index)
{
   const SliderConstraintData& slider = rig.sliders[index];
   SliderValue value = (index < static_cast<int>(pose.sliders.size())) ? pose.sliders[index] : slider.setup;
   if (slider.isDrivenByBone())
   {
      value.frame = drivenFrame(slider, world.bones[slider.source], pose.bones[slider.source]);
   }
   applySliderBones(rig, slider, value, pose);
   updateWorld(rig, pose, world, -1);
}

// Runs FK and all constraints; `pose` receives the constrained local transforms. Path
// constraints follow the paths `skin` shows. Physics constraints run only with a
// `physicsStep`; a solved pose gets FK only.
WorldPose solveInPlace(const Rig& rig, Pose& pose, int skin, PhysicsStep* physicsStep = nullptr)
{
   WorldPose world;
   world.bones.resize(rig.bones.size());
   updateWorld(rig, pose, world, -1);
   if (pose.isSolved)
   {
      return world;
   }
   for (const ConstraintStep& step : rig.constraintSolveOrder())
   {
      switch (step.kind)
      {
         case ConstraintStep::Kind::Ik:
            applyIkConstraint(rig, pose, world, step.index);
            break;
         case ConstraintStep::Kind::Transform:
            applyTransformConstraint(rig, pose, world, step.index);
            break;
         case ConstraintStep::Kind::Path:
            applyPathConstraint(rig, pose, world, step.index, skin);
            break;
         case ConstraintStep::Kind::Slider:
            applySlider(rig, pose, world, step.index);
            break;
         case ConstraintStep::Kind::Physics:
            if (physicsStep != nullptr)
            {
               physicsStep->run(step.index, pose, world);
            }
            break;
      }
   }
   return world;
}
}  // namespace

std::vector<std::optional<Color>>
blendDarkColors(const std::vector<std::optional<Color>>& a, const std::vector<std::optional<Color>>& b, double t)
{
   std::vector<std::optional<Color>> result = (t < 0.5) ? a : b;
   for (size_t i = 0; (i < a.size()) && (i < b.size()); ++i)
   {
      if (a[i] && b[i])
      {
         result[i] = interpolate(*a[i], *b[i], t);
      }
   }
   return result;
}

Pose setupPose(const Rig& rig)
{
   Pose pose;
   for (const BoneData& bone : rig.bones)
   {
      pose.bones.push_back(setupLocal(bone));
   }
   for (const SlotData& slot : rig.slots)
   {
      pose.attachments.push_back(slot.setupAttachment);
      pose.colors.push_back(slot.color);
      pose.darkColors.push_back(slot.dark);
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
   for (const SliderConstraintData& slider : rig.sliders)
   {
      pose.sliders.push_back(slider.setup);
   }
   for (const TransformConstraintData& transform : rig.transformConstraints)
   {
      pose.transforms.push_back(transform.setup);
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

// The attachment a deform or sequence timeline names: its skin's own, or the default one.
const RegionAttachment* attachmentOf(const Rig& rig, const DeformTarget& target)
{
   const auto skin = std::ranges::find(rig.skins, target.skin, &Skin::name);
   const RegionAttachment* own = (skin != rig.skins.end()) ? skin->find(target.slot, target.attachment) : nullptr;
   return (own != nullptr) ? own : rig.findAttachment(target.slot, target.attachment);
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
      if (const auto s = sampleKeys(timelines.shear, frame))
      {
         local.shear = setup.shear + *s;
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
   for (const auto& [slider, timelines] : animation.sliders)
   {
      if (slider < static_cast<int>(pose.sliders.size()))
      {
         SliderValue& value = pose.sliders[slider];
         value.frame = sampleKeys(timelines.frame, frame).value_or(value.frame);
         value.mix = sampleKeys(timelines.mix, frame).value_or(value.mix);
      }
   }
   for (const auto& [constraint, timelines] : animation.paths)
   {
      if (constraint < static_cast<int>(pose.paths.size()))
      {
         samplePathTimelines(timelines, frame, pose.paths[constraint]);
      }
   }
   for (const auto& [constraint, keys] : animation.transforms)
   {
      if (const auto mix = sampleKeys(keys, frame); mix && (constraint < static_cast<int>(pose.transforms.size())))
      {
         pose.transforms[constraint] = *mix;
      }
   }
   for (const auto& [slot, keys] : animation.colors)
   {
      if (const auto color = sampleKeys(keys, frame); color && (slot < static_cast<int>(pose.colors.size())))
      {
         pose.colors[slot] = *color;
      }
   }
   for (const auto& [slot, keys] : animation.darkColors)
   {
      if (const auto dark = sampleKeys(keys, frame); dark && (slot < static_cast<int>(pose.darkColors.size())))
      {
         pose.darkColors[slot] = *dark;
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
   for (const auto& [target, keys] : animation.sequences)
   {
      const RegionAttachment* attachment = attachmentOf(rig, target);
      const auto after = std::ranges::upper_bound(keys, static_cast<int>(std::floor(frame)), {}, &Key<SequenceKey>::frame);
      if ((attachment != nullptr) && attachment->sequence && (after != keys.begin()))
      {
         const Key<SequenceKey>& key = *std::prev(after);
         pose.sequenceIndices[target] = sequenceIndexAt(key.value, attachment->sequence->count, frame - key.frame);
      }
   }
   return pose;
}

WorldPose solveWorld(const Rig& rig, const Pose& pose, int skin)
{
   Pose working = pose;
   return solveInPlace(rig, working, skin);
}

Pose bakeIk(const Rig& rig, const Pose& pose, int skin)
{
   Pose working = pose;
   solveInPlace(rig, working, skin);
   return working;
}

WorldPose solveAndBakeIk(const Rig& rig, Pose& pose, int skin)
{
   return solveInPlace(rig, pose, skin);
}

WorldPose solveWithPhysics(const Rig& rig, Pose& pose, PhysicsStep& physicsStep)
{
   WorldPose world = solveInPlace(rig, pose, defaultSkin, &physicsStep);
   pose.isSolved = true;
   return world;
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
      result.bones[i].shear = interpolate(a.bones[i].shear, b.bones[i].shear, t);
   }
   for (size_t i = 0; (i < result.ik.size()) && (i < b.ik.size()); ++i)
   {
      result.ik[i] = interpolate(a.ik[i], b.ik[i], t);
   }
   for (size_t i = 0; (i < result.sliders.size()) && (i < b.sliders.size()); ++i)
   {
      result.sliders[i] = interpolate(a.sliders[i], b.sliders[i], t);
   }
   for (size_t i = 0; (i < result.paths.size()) && (i < b.paths.size()); ++i)
   {
      result.paths[i] = interpolate(a.paths[i], b.paths[i], t);
   }
   for (size_t i = 0; (i < result.transforms.size()) && (i < b.transforms.size()); ++i)
   {
      result.transforms[i] = interpolate(a.transforms[i], b.transforms[i], t);
   }
   for (size_t i = 0; (i < result.colors.size()) && (i < b.colors.size()); ++i)
   {
      result.colors[i] = interpolate(a.colors[i], b.colors[i], t);
   }
   result.darkColors = blendDarkColors(a.darkColors, b.darkColors, t);
   result.deforms = blendDeforms(a.deforms, b.deforms, t);
   if (t >= 0.5)
   {
      result.attachments = b.attachments;
      result.sequenceIndices = b.sequenceIndices;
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
