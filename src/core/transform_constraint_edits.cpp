#include "core/transform_constraint_edits.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "core/rig_building.h"

namespace
{
constexpr const char* nameSuffix = "_copy";

double angleDegrees(double x, double y)
{
   return radiansToDegrees(std::atan2(y, x));
}

// The lean of a world transform's y axis away from a right angle to its x axis, in degrees.
double shearDegrees(const Affine& m)
{
   return angleDegrees(m.b, m.d) - angleDegrees(m.a, m.c);
}

void keepInPlaceInWorld(TransformConstraintData& constraint, const Affine& target, const Affine& bone)
{
   const double reflect = target.isMirrored() ? -1.0 : 1.0;
   const double targetScaleX = std::hypot(target.a, target.c);
   const double targetScaleY = std::hypot(target.b, target.d);
   if (constraint.isRelative)
   {
      constraint.offsetRotation = -angleDegrees(target.a, target.c) * reflect;
      constraint.offset = target.inverse().apply({0, 0});
      constraint.offsetScale = {1 - targetScaleX, 1 - targetScaleY};
      constraint.offsetShearY = (90 - wrapDegrees(shearDegrees(target))) * reflect;
      return;
   }
   constraint.offsetRotation = wrapDegrees(angleDegrees(bone.a, bone.c) - angleDegrees(target.a, target.c)) * reflect;
   constraint.offset = target.inverse().apply({bone.tx, bone.ty});
   constraint.offsetScale = {std::hypot(bone.a, bone.c) - targetScaleX, std::hypot(bone.b, bone.d) - targetScaleY};
   constraint.offsetShearY = wrapDegrees(shearDegrees(bone) - shearDegrees(target)) * reflect;
}

void keepInPlaceLocally(TransformConstraintData& constraint, const BoneLocal& target, const BoneLocal& bone)
{
   if (constraint.isRelative)
   {
      constraint.offsetRotation = -target.rotation;
      constraint.offset = Vec2{0, 0} - target.position;
      constraint.offsetScale = {1 - target.scale.x, 1 - target.scale.y};
      constraint.offsetShearY = -target.shear.y;
      return;
   }
   constraint.offsetRotation = wrapDegrees(bone.rotation - target.rotation);
   constraint.offset = bone.position - target.position;
   // The runtimes divide the blended scale by the bone's own one (see constrainedLocal).
   constraint.offsetScale = {bone.scale.x * bone.scale.x - target.scale.x, bone.scale.y * bone.scale.y - target.scale.y};
   constraint.offsetShearY = bone.shear.y - target.shear.y;
}

template <typename Value>
std::map<int, Value> withoutIndex(const std::map<int, Value>& values, int removed)
{
   std::map<int, Value> result;
   for (const auto& [index, value] : values)
   {
      if (index != removed)
      {
         result[(index > removed) ? index - 1 : index] = value;
      }
   }
   return result;
}
}  // namespace

void keepInPlace(TransformConstraintData& constraint, const Rig& rig)
{
   const int bone = constraint.bones.front();
   if (constraint.isLocal)
   {
      keepInPlaceLocally(constraint, setupLocal(rig.bones[constraint.target]), setupLocal(rig.bones[bone]));
      return;
   }
   const WorldPose world = setupWorldWithoutIk(rig);
   keepInPlaceInWorld(constraint, world.bones[constraint.target], world.bones[bone]);
}

int addTransformConstraint(Project& project, int bone, int target)
{
   Rig& rig = project.spine.rig;
   TransformConstraintData constraint;
   constraint.name =
      uniqueName(rig.bones[bone].name + nameSuffix, [&rig](const std::string& name) { return rig.findTransformConstraint(name) >= 0; });
   constraint.bones = {bone};
   constraint.target = target;
   constraint.order = rig.nextConstraintOrder();
   keepInPlace(constraint, rig);
   rig.transformConstraints.push_back(constraint);
   for (SavedPose& saved : project.poses)
   {
      if (saved.pose.transforms.size() + 1 == rig.transformConstraints.size())
      {
         saved.pose.transforms.push_back(constraint.setup);
      }
   }
   return static_cast<int>(rig.transformConstraints.size()) - 1;
}

void removeTransformConstraint(Project& project, int constraint)
{
   std::vector<TransformConstraintData>& constraints = project.spine.rig.transformConstraints;
   constraints.erase(constraints.begin() + constraint);
   for (Animation& animation : project.spine.animations)
   {
      animation.transforms = withoutIndex(animation.transforms, constraint);
   }
   for (SavedPose& saved : project.poses)
   {
      if (constraint < static_cast<int>(saved.pose.transforms.size()))
      {
         saved.pose.transforms.erase(saved.pose.transforms.begin() + constraint);
      }
   }
}

void detachTransformConstraintsFromBone(Project& project, int bone)
{
   std::vector<TransformConstraintData>& constraints = project.spine.rig.transformConstraints;
   for (TransformConstraintData& constraint : constraints)
   {
      std::erase(constraint.bones, bone);
   }
   for (int c = static_cast<int>(constraints.size()) - 1; c >= 0; --c)
   {
      if ((constraints[c].target == bone) || constraints[c].bones.empty())
      {
         removeTransformConstraint(project, c);
      }
   }
}

void renumberTransformConstraintBones(Rig& rig, const std::vector<int>& newIndex)
{
   for (TransformConstraintData& constraint : rig.transformConstraints)
   {
      for (int& bone : constraint.bones)
      {
         bone = newIndex[bone];
      }
      std::erase(constraint.bones, -1);
      constraint.target = newIndex[constraint.target];
   }
}
