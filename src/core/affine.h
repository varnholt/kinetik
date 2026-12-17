#pragma once

#include <cmath>
#include <numbers>

struct Vec2
{
   double x{};
   double y{};

   friend bool operator==(Vec2, Vec2) = default;

   friend Vec2 operator+(Vec2 a, Vec2 b)
   {
      return {a.x + b.x, a.y + b.y};
   }

   friend Vec2 operator-(Vec2 a, Vec2 b)
   {
      return {a.x - b.x, a.y - b.y};
   }

   friend Vec2 operator*(Vec2 a, double s)
   {
      return {a.x * s, a.y * s};
   }
};

inline double lengthOf(Vec2 v)
{
   return std::hypot(v.x, v.y);
}

inline double degreesToRadians(double degrees)
{
   return degrees * std::numbers::pi / 180.0;
}

inline double radiansToDegrees(double radians)
{
   return radians * 180.0 / std::numbers::pi;
}

// Angle of a direction in degrees, counter-clockwise from +x (y up, as in Spine).
inline double directionDegrees(Vec2 v)
{
   return radiansToDegrees(std::atan2(v.y, v.x));
}

// Wraps an angle difference into (-180, 180].
inline double wrapDegrees(double degrees)
{
   degrees = std::fmod(degrees, 360.0);
   if (degrees > 180.0)
   {
      degrees -= 360.0;
   }
   else if (degrees <= -180.0)
   {
      degrees += 360.0;
   }
   return degrees;
}

// 2x3 affine transform: p' = (a * x + b * y + tx, c * x + d * y + ty).
struct Affine
{
   // Below this, the transform collapses to a line or point and has no usable inverse.
   static constexpr double singularDeterminant = 1e-12;

   double a = 1;
   double b = 0;
   double c = 0;
   double d = 1;
   double tx = 0;
   double ty = 0;

   Vec2 apply(Vec2 p) const
   {
      return {a * p.x + b * p.y + tx, c * p.x + d * p.y + ty};
   }

   Vec2 applyToDirection(Vec2 v) const
   {
      return {a * v.x + b * v.y, c * v.x + d * v.y};
   }

   double determinant() const
   {
      return a * d - b * c;
   }

   // True if the transform flips one axis (a negative scale on one side).
   bool isMirrored() const
   {
      return determinant() < 0;
   }

   Affine inverse() const
   {
      const double det = determinant();
      const double inv = (std::abs(det) > singularDeterminant) ? (1.0 / det) : 0.0;
      Affine r;
      r.a = d * inv;
      r.b = -b * inv;
      r.c = -c * inv;
      r.d = a * inv;
      r.tx = -(r.a * tx + r.b * ty);
      r.ty = -(r.c * tx + r.d * ty);
      return r;
   }

   friend Affine operator*(const Affine& l, const Affine& r)
   {
      Affine m;
      m.a = l.a * r.a + l.b * r.c;
      m.b = l.a * r.b + l.b * r.d;
      m.c = l.c * r.a + l.d * r.c;
      m.d = l.c * r.b + l.d * r.d;
      m.tx = l.a * r.tx + l.b * r.ty + l.tx;
      m.ty = l.c * r.tx + l.d * r.ty + l.ty;
      return m;
   }

   static Affine translation(Vec2 t)
   {
      Affine m;
      m.tx = t.x;
      m.ty = t.y;
      return m;
   }

   // Rotation (degrees, counter-clockwise in a y-up space) and scale, then translation.
   static Affine fromTransform(Vec2 position, double rotationDegrees, Vec2 scale)
   {
      const double r = degreesToRadians(rotationDegrees);
      const double cs = std::cos(r);
      const double sn = std::sin(r);
      Affine m;
      m.a = cs * scale.x;
      m.b = -sn * scale.y;
      m.c = sn * scale.x;
      m.d = cs * scale.y;
      m.tx = position.x;
      m.ty = position.y;
      return m;
   }
};
