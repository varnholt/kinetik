#include "core/transform_constraint.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// The formulas follow TransformConstraint of the Spine runtimes 4.1 (esotericsoftware
// spine-runtimes): applyAbsoluteWorld, applyRelativeWorld, applyAbsoluteLocal and
// applyRelativeLocal. The mapped ones follow the properties of Spine 4.3's TransformConstraintData.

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

// The share of `property` the bones take.
double mixOf(const TransformMix& mix, BoneProperty property)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         return mix.rotate;
      case BoneProperty::X:
         return mix.x;
      case BoneProperty::Y:
         return mix.y;
      case BoneProperty::ScaleX:
         return mix.scaleX;
      case BoneProperty::ScaleY:
         return mix.scaleY;
      case BoneProperty::ShearY:
         return mix.shearY;
   }
   return 0;
}

// What the constraint adds to the target's `property` before it is mapped.
double offsetOf(const TransformConstraintData& data, BoneProperty property)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         return data.offsetRotation;
      case BoneProperty::X:
         return data.offset.x;
      case BoneProperty::Y:
         return data.offset.y;
      case BoneProperty::ScaleX:
         return data.offsetScale.x;
      case BoneProperty::ScaleY:
         return data.offsetScale.y;
      case BoneProperty::ShearY:
         return data.offsetShearY;
   }
   return 0;
}

// The target's property with the constraint's offset. In the world the position's offset lies in the
// target's space, and a mirrored target turns the other way.
double sourceValue(const TransformConstraintData& data, BoneProperty property, const Affine& world, const BoneLocal& local)
{
   if (data.isSourceLocal)
   {
      return propertyValue(property, local) + offsetOf(data, property);
   }
   if (property == BoneProperty::X)
   {
      return world.apply(data.offset).x;
   }
   if (property == BoneProperty::Y)
   {
      return world.apply(data.offset).y;
   }
   if (property == BoneProperty::Rotate)
   {
      const double degrees = propertyValue(property, world) + (world.isMirrored() ? -data.offsetRotation : data.offsetRotation);
      return (degrees < 0) ? (degrees + 360.0) : degrees;
   }
   return propertyValue(property, world) + offsetOf(data, property);
}

double mappedValue(const PropertyMapping& mapping, double source, bool isClamped)
{
   const double value = mapping.toOffset + (source - mapping.fromOffset) * mapping.scale;
   return isClamped ? std::clamp(value, std::min(mapping.toOffset, mapping.max), std::max(mapping.toOffset, mapping.max)) : value;
}

// The factor that brings a scale of `current` as far to `wanted` as `mix` says.
double scaleFactor(double current, double wanted, double mix, bool isAdded)
{
   if (isAdded)
   {
      return 1.0 + (wanted - 1.0) * mix;
   }
   return (current != 0) ? (1.0 + (wanted - current) * mix / current) : 1.0;
}

void applyToWorld(Affine& bone, BoneProperty property, double value, double mix, bool isAdded)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         turn(bone, wrapRadians(degreesToRadians(value) - (isAdded ? 0.0 : std::atan2(bone.c, bone.a))) * mix);
         break;
      case BoneProperty::X:
         bone.tx += (value - (isAdded ? 0.0 : bone.tx)) * mix;
         break;
      case BoneProperty::Y:
         bone.ty += (value - (isAdded ? 0.0 : bone.ty)) * mix;
         break;
      case BoneProperty::ScaleX:
      {
         const double factor = scaleFactor(axisLength(bone.a, bone.c), value, mix, isAdded);
         bone.a *= factor;
         bone.c *= factor;
         break;
      }
      case BoneProperty::ScaleY:
      {
         const double factor = scaleFactor(axisLength(bone.b, bone.d), value, mix, isAdded);
         bone.b *= factor;
         bone.d *= factor;
         break;
      }
      case BoneProperty::ShearY:
      {
         const double yAxis = std::atan2(bone.d, bone.b);
         const double lean =
            isAdded ? degreesToRadians(value) : wrapRadians(degreesToRadians(value) + pi / 2 - (yAxis - std::atan2(bone.c, bone.a)));
         pointYAxis(bone, yAxis + lean * mix);
         break;
      }
   }
}

void applyToLocal(BoneLocal& bone, BoneProperty property, double value, double mix, bool isAdded)
{
   const auto approach = [&](double& current) { current += (value - (isAdded ? 0.0 : current)) * mix; };
   switch (property)
   {
      case BoneProperty::Rotate:
         approach(bone.rotation);
         break;
      case BoneProperty::X:
         approach(bone.position.x);
         break;
      case BoneProperty::Y:
         approach(bone.position.y);
         break;
      case BoneProperty::ScaleX:
         bone.scale.x *= scaleFactor(bone.scale.x, value, mix, isAdded);
         break;
      case BoneProperty::ScaleY:
         bone.scale.y *= scaleFactor(bone.scale.y, value, mix, isAdded);
         break;
      case BoneProperty::ShearY:
         approach(bone.shear.y);
         break;
   }
}

// Calls `apply(property, value, mix)` for each mapping the constraint follows at all.
template <typename Apply>
void forEachMapped(
   const TransformConstraintData& data,
   const TransformMix& mix,
   const Affine& target,
   const BoneLocal& targetLocal,
   Apply&& apply
)
{
   for (const PropertyMapping& mapping : data.mappings)
   {
      if (const double share = mixOf(mix, mapping.to); share != 0)
      {
         apply(mapping.to, mappedValue(mapping, sourceValue(data, mapping.from, target, targetLocal), data.isClamped), share);
      }
   }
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

double propertyValue(BoneProperty property, const Affine& world)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         return radiansToDegrees(std::atan2(world.c, world.a));
      case BoneProperty::X:
         return world.tx;
      case BoneProperty::Y:
         return world.ty;
      case BoneProperty::ScaleX:
         return axisLength(world.a, world.c);
      case BoneProperty::ScaleY:
         return axisLength(world.b, world.d);
      case BoneProperty::ShearY:
         return radiansToDegrees(std::atan2(world.d, world.b) - std::atan2(world.c, world.a) - pi / 2);
   }
   return 0;
}

double propertyValue(BoneProperty property, const BoneLocal& local)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         return local.rotation;
      case BoneProperty::X:
         return local.position.x;
      case BoneProperty::Y:
         return local.position.y;
      case BoneProperty::ScaleX:
         return local.scale.x;
      case BoneProperty::ScaleY:
         return local.scale.y;
      case BoneProperty::ShearY:
         return local.shear.y;
   }
   return 0;
}

Affine mappedWorld(
   const TransformConstraintData& data,
   const TransformMix& mix,
   const Affine& target,
   const BoneLocal& targetLocal,
   const Affine& bone
)
{
   Affine result = bone;
   forEachMapped(
      data,
      mix,
      target,
      targetLocal,
      [&](BoneProperty property, double value, double share) { applyToWorld(result, property, value, share, data.isRelative); }
   );
   return result;
}

BoneLocal mappedLocal(
   const TransformConstraintData& data,
   const TransformMix& mix,
   const Affine& target,
   const BoneLocal& targetLocal,
   const BoneLocal& bone
)
{
   BoneLocal result = bone;
   forEachMapped(
      data,
      mix,
      target,
      targetLocal,
      [&](BoneProperty property, double value, double share) { applyToLocal(result, property, value, share, data.isRelative); }
   );
   return result;
}

bool isOff(const TransformMix& mix)
{
   return (mix.rotate == 0) && (mix.x == 0) && (mix.y == 0) && (mix.scaleX == 0) && (mix.scaleY == 0) && (mix.shearY == 0);
}
