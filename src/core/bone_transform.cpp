#include "core/bone_transform.h"

#include <algorithm>

// The formulas follow Bone.updateWorldTransform of the Spine runtimes (esotericsoftware
// spine-runtimes), with the skeleton's own scale left at 1.

namespace
{
constexpr double collapsedAxisSquared = 1e-4;  // Spine's limit below which the parent's x axis has no direction
constexpr double collapsedLength = 1e-5;       // Spine's limit below which a direction is not normalised

Affine withoutTranslation(const Affine& m)
{
   Affine r = m;
   r.tx = 0;
   r.ty = 0;
   return r;
}

Affine rotationAndScale(double rotationDegrees, Vec2 scale)
{
   return Affine::fromTransform({0, 0}, rotationDegrees, scale);
}

// noRotationOrReflection: the frame the bone's own transform is applied in. It stretches like the
// parent along and across the parent's x axis, but does not turn or mirror.
Affine scaleOnlyFrame(const Affine& parent)
{
   double pa = parent.a;
   double pb = parent.b;
   double pc = parent.c;
   double pd = parent.d;
   double parentDegrees = 0;
   const double axisSquared = pa * pa + pc * pc;
   if (axisSquared > collapsedAxisSquared)
   {
      const double across = std::abs(pa * pd - pb * pc) / axisSquared;
      pb = pc * across;
      pd = pa * across;
      parentDegrees = radiansToDegrees(std::atan2(pc, pa));
   }
   else
   {
      pa = 0;
      pc = 0;
      parentDegrees = 90 - radiansToDegrees(std::atan2(pd, pb));
   }
   Affine stretch;
   stretch.a = pa;
   stretch.b = -pb;
   stretch.c = pc;
   stretch.d = pd;
   return stretch * rotationAndScale(-parentDegrees, {1, 1});
}

// noScale and noScaleOrReflection: a frame without scale, turned the way the parent turns the
// bone's own rotation. noScale keeps the parent's mirroring.
Affine unscaledFrame(TransformMode mode, const Affine& parent, double rotationDegrees)
{
   const double radians = degreesToRadians(rotationDegrees);
   double za = parent.a * std::cos(radians) + parent.b * std::sin(radians);
   double zc = parent.c * std::cos(radians) + parent.d * std::sin(radians);
   double s = std::hypot(za, zc);
   if (s > collapsedLength)
   {
      s = 1 / s;
   }
   za *= s;
   zc *= s;
   s = std::hypot(za, zc);
   if ((mode == TransformMode::NoScale) && parent.isMirrored())
   {
      s = -s;
   }
   const double across = std::numbers::pi / 2 + std::atan2(zc, za);
   Affine frame;
   frame.a = za;
   frame.b = std::cos(across) * s;
   frame.c = zc;
   frame.d = std::sin(across) * s;
   return frame;
}

bool dropsScale(TransformMode mode)
{
   return (mode == TransformMode::NoScale) || (mode == TransformMode::NoScaleOrReflection);
}
}  // namespace

Affine boneWorld(TransformMode mode, const Affine& parent, const BoneLocal& local)
{
   Affine world;
   switch (mode)
   {
      case TransformMode::Normal:
         world = withoutTranslation(parent) * rotationAndScale(local.rotation, local.scale);
         break;
      case TransformMode::OnlyTranslation:
         world = rotationAndScale(local.rotation, local.scale);
         break;
      case TransformMode::NoRotationOrReflection:
         world = scaleOnlyFrame(parent) * rotationAndScale(local.rotation, local.scale);
         break;
      case TransformMode::NoScale:
      case TransformMode::NoScaleOrReflection:
         world = unscaledFrame(mode, parent, local.rotation) * rotationAndScale(0, local.scale);
         break;
   }
   const Vec2 origin = parent.apply(local.position);
   world.tx = origin.x;
   world.ty = origin.y;
   return world;
}

BoneLocal boneLocalFromWorld(TransformMode mode, const Affine& parent, const Affine& world)
{
   Affine frame;
   double frameDegrees = 0;  // the turn the no-scale frames already hold
   if (dropsScale(mode))
   {
      // The world x axis points where the parent turns the bone's own rotation.
      const Vec2 axis = withoutTranslation(parent).inverse().applyToDirection({world.a, world.c});
      frameDegrees = directionDegrees(axis);
      frame = unscaledFrame(mode, parent, frameDegrees);
   }
   else if (mode == TransformMode::Normal)
   {
      frame = withoutTranslation(parent);
   }
   else if (mode == TransformMode::NoRotationOrReflection)
   {
      frame = scaleOnlyFrame(parent);
   }
   const Affine own = frame.inverse() * withoutTranslation(world);
   const double scaleX = std::hypot(own.a, own.c);
   const double scaleY = (scaleX > 0.0) ? (own.determinant() / scaleX) : std::hypot(own.b, own.d);
   const double rotation = radiansToDegrees(std::atan2(own.c, own.a)) + frameDegrees;
   return {parent.inverse().apply({world.tx, world.ty}), rotation, {scaleX, scaleY}};
}

bool inheritsReflection(TransformMode mode)
{
   return (mode == TransformMode::Normal) || (mode == TransformMode::NoScale);
}

const char* transformModeName(TransformMode mode)
{
   switch (mode)
   {
      case TransformMode::OnlyTranslation:
         return "onlyTranslation";
      case TransformMode::NoRotationOrReflection:
         return "noRotationOrReflection";
      case TransformMode::NoScale:
         return "noScale";
      case TransformMode::NoScaleOrReflection:
         return "noScaleOrReflection";
      case TransformMode::Normal:
         break;
   }
   return "normal";
}

TransformMode transformModeNamed(const std::string& name)
{
   const auto known = std::ranges::find_if(allTransformModes, [&name](TransformMode mode) { return name == transformModeName(mode); });
   return (known != allTransformModes.end()) ? *known : TransformMode::Normal;
}
