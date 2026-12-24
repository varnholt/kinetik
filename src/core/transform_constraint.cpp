#include "core/transform_constraint.h"

#include <cmath>
#include <numbers>

// The formulas follow TransformConstraint of the Spine runtimes 4.1 (esotericsoftware
// spine-runtimes): applyAbsoluteWorld, applyRelativeWorld, applyAbsoluteLocal and
// applyRelativeLocal.

namespace
{
constexpr double pi = std::numbers::pi;

// Wraps an angle in radians into [-pi, pi].
double wrapRadians(double r)
{
   if (r > pi)
   {
      return r - 2 * pi;
   }
   if (r < -pi)
   {
      return r + 2 * pi;
   }
   return r;
}

double axisLength(double x, double y)
{
   return std::hypot(x, y);
}

// Turns the bone's axes by `r` radians around its origin.
void turn(Affine& bone, double r)
{
   const double cs = std::cos(r);
   const double sn = std::sin(r);
   const Affine before = bone;
   bone.a = cs * before.a - sn * before.c;
   bone.b = cs * before.b - sn * before.d;
   bone.c = sn * before.a + cs * before.c;
   bone.d = sn * before.b + cs * before.d;
}

// Points the bone's y axis at `r` radians, keeping its length.
void pointYAxis(Affine& bone, double r)
{
   const double length = axisLength(bone.b, bone.d);
   bone.b = std::cos(r) * length;
   bone.d = std::sin(r) * length;
}

Affine absoluteWorld(const TransformConstraintData& data, const TransformMix& mix, const Affine& target, Affine bone)
{
   const double reflect = target.isMirrored() ? -1.0 : 1.0;
   const double offsetRotation = degreesToRadians(data.offsetRotation) * reflect;
   const double offsetShearY = degreesToRadians(data.offsetShearY) * reflect;
   if (mix.rotate != 0)
   {
      turn(bone, wrapRadians(std::atan2(target.c, target.a) - std::atan2(bone.c, bone.a) + offsetRotation) * mix.rotate);
   }
   if ((mix.x != 0) || (mix.y != 0))
   {
      const Vec2 point = target.apply(data.offset);
      bone.tx += (point.x - bone.tx) * mix.x;
      bone.ty += (point.y - bone.ty) * mix.y;
   }
   if (mix.scaleX != 0)
   {
      const double s = axisLength(bone.a, bone.c);
      const double factor = (s != 0) ? (s + (axisLength(target.a, target.c) - s + data.offsetScale.x) * mix.scaleX) / s : 0.0;
      bone.a *= factor;
      bone.c *= factor;
   }
   if (mix.scaleY != 0)
   {
      const double s = axisLength(bone.b, bone.d);
      const double factor = (s != 0) ? (s + (axisLength(target.b, target.d) - s + data.offsetScale.y) * mix.scaleY) / s : 0.0;
      bone.b *= factor;
      bone.d *= factor;
   }
   if (mix.shearY > 0)
   {
      const double by = std::atan2(bone.d, bone.b);
      const double r = wrapRadians(std::atan2(target.d, target.b) - std::atan2(target.c, target.a) - (by - std::atan2(bone.c, bone.a)));
      pointYAxis(bone, by + (r + offsetShearY) * mix.shearY);
   }
   return bone;
}

Affine relativeWorld(const TransformConstraintData& data, const TransformMix& mix, const Affine& target, Affine bone)
{
   const double reflect = target.isMirrored() ? -1.0 : 1.0;
   const double offsetRotation = degreesToRadians(data.offsetRotation) * reflect;
   const double offsetShearY = degreesToRadians(data.offsetShearY) * reflect;
   if (mix.rotate != 0)
   {
      turn(bone, wrapRadians(std::atan2(target.c, target.a) + offsetRotation) * mix.rotate);
   }
   if ((mix.x != 0) || (mix.y != 0))
   {
      const Vec2 point = target.apply(data.offset);
      bone.tx += point.x * mix.x;
      bone.ty += point.y * mix.y;
   }
   if (mix.scaleX != 0)
   {
      const double factor = (axisLength(target.a, target.c) - 1 + data.offsetScale.x) * mix.scaleX + 1;
      bone.a *= factor;
      bone.c *= factor;
   }
   if (mix.scaleY != 0)
   {
      const double factor = (axisLength(target.b, target.d) - 1 + data.offsetScale.y) * mix.scaleY + 1;
      bone.b *= factor;
      bone.d *= factor;
   }
   if (mix.shearY > 0)
   {
      const double r = wrapRadians(std::atan2(target.d, target.b) - std::atan2(target.c, target.a));
      pointYAxis(bone, std::atan2(bone.d, bone.b) + (r - pi / 2 + offsetShearY) * mix.shearY);
   }
   return bone;
}

BoneLocal absoluteLocal(const TransformConstraintData& data, const TransformMix& mix, const BoneLocal& target, BoneLocal bone)
{
   if (mix.rotate != 0)
   {
      bone.rotation += wrapDegrees(target.rotation - bone.rotation + data.offsetRotation) * mix.rotate;
   }
   bone.position.x += (target.position.x - bone.position.x + data.offset.x) * mix.x;
   bone.position.y += (target.position.y - bone.position.y + data.offset.y) * mix.y;
   // As in the runtimes, the blended scale is divided by the bone's own scale.
   if ((mix.scaleX != 0) && (bone.scale.x != 0))
   {
      bone.scale.x = (bone.scale.x + (target.scale.x - bone.scale.x + data.offsetScale.x) * mix.scaleX) / bone.scale.x;
   }
   if ((mix.scaleY != 0) && (bone.scale.y != 0))
   {
      bone.scale.y = (bone.scale.y + (target.scale.y - bone.scale.y + data.offsetScale.y) * mix.scaleY) / bone.scale.y;
   }
   if (mix.shearY != 0)
   {
      bone.shear.y += wrapDegrees(target.shear.y - bone.shear.y + data.offsetShearY) * mix.shearY;
   }
   return bone;
}

BoneLocal relativeLocal(const TransformConstraintData& data, const TransformMix& mix, const BoneLocal& target, BoneLocal bone)
{
   bone.rotation += (target.rotation + data.offsetRotation) * mix.rotate;
   bone.position.x += (target.position.x + data.offset.x) * mix.x;
   bone.position.y += (target.position.y + data.offset.y) * mix.y;
   bone.scale.x *= (target.scale.x - 1 + data.offsetScale.x) * mix.scaleX + 1;
   bone.scale.y *= (target.scale.y - 1 + data.offsetScale.y) * mix.scaleY + 1;
   bone.shear.y += (target.shear.y + data.offsetShearY) * mix.shearY;
   return bone;
}
}  // namespace

Affine constrainedWorld(const TransformConstraintData& data, const TransformMix& mix, const Affine& target, const Affine& bone)
{
   return data.isRelative ? relativeWorld(data, mix, target, bone) : absoluteWorld(data, mix, target, bone);
}

BoneLocal constrainedLocal(const TransformConstraintData& data, const TransformMix& mix, const BoneLocal& target, const BoneLocal& bone)
{
   return data.isRelative ? relativeLocal(data, mix, target, bone) : absoluteLocal(data, mix, target, bone);
}

bool isOff(const TransformMix& mix)
{
   return (mix.rotate == 0) && (mix.x == 0) && (mix.y == 0) && (mix.scaleX == 0) && (mix.scaleY == 0) && (mix.shearY == 0);
}
