#include "core/animation.h"

#include <cmath>

namespace
{
// Spine samples a bezier at ten even steps of the curve parameter and interpolates linearly in
// between; doing the same keeps every frame identical to the Spine runtimes.
constexpr int bezierSegments = 10;

double cubic(double p1, double p2, double t)
{
   const double u = 1.0 - t;
   return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}
}  // namespace

double Curve::progressAt(double t) const
{
   t = std::clamp(t, 0.0, 1.0);
   switch (type)
   {
      case CurveType::Linear:
         return t;
      case CurveType::Stepped:
         return 0.0;
      case CurveType::Bezier:
         break;
   }

   double previousX = 0.0;
   double previousY = 0.0;
   for (int i = 1; i <= bezierSegments; ++i)
   {
      const double s = static_cast<double>(i) / bezierSegments;
      const double x = cubic(handles[0], handles[2], s);
      const double y = cubic(handles[1], handles[3], s);
      if ((x >= t) && (x > previousX))
      {
         return previousY + (t - previousX) / (x - previousX) * (y - previousY);
      }
      previousX = x;
      previousY = y;
   }
   return previousY;
}

const std::vector<EasingPreset>& easingPresets()
{
   static const std::vector<EasingPreset> presets{
      {"Linear", {CurveType::Linear, {0, 0, 1, 1}}},
      {"Stepped (hold)", {CurveType::Stepped, {0, 0, 1, 1}}},
      {"Ease in-out", {CurveType::Bezier, {0.42, 0.0, 0.58, 1.0}}},
      {"Ease in", {CurveType::Bezier, {0.42, 0.0, 1.0, 1.0}}},
      {"Ease out", {CurveType::Bezier, {0.0, 0.0, 0.58, 1.0}}},
      {"Snappy (fast out)", {CurveType::Bezier, {0.1, 0.8, 0.2, 1.0}}},
      {"Overshoot", {CurveType::Bezier, {0.34, 1.56, 0.64, 1.0}}},
      {"Anticipate", {CurveType::Bezier, {0.36, -0.5, 0.66, 1.0}}},
   };
   return presets;
}

int Animation::lastKeyFrame() const
{
   int last = 0;
   forEachKeyList(
      *this,
      [&last](const auto& keys)
      {
         for (const auto& key : keys)
         {
            last = std::max(last, key.frame);
         }
      }
   );
   return last;
}

bool Animation::hasKeyAt(int frame) const
{
   bool found = false;
   forEachKeyList(
      *this,
      [frame, &found](const auto& keys)
      { found = found || std::ranges::any_of(keys, [frame](const auto& key) { return key.frame == frame; }); }
   );
   return found;
}

std::vector<int> Animation::playbackFrames() const
{
   std::vector<int> frames;
   for (int f = 0; f < frameCount; ++f)
   {
      frames.push_back(f);
   }
   if (loopMode == LoopMode::PingPong)
   {
      for (int f = frameCount - 2; f >= 1; --f)
      {
         frames.push_back(f);
      }
   }
   return frames;
}

double interpolate(double a, double b, double t)
{
   return a + (b - a) * t;
}

Vec2 interpolate(Vec2 a, Vec2 b, double t)
{
   return {interpolate(a.x, b.x, t), interpolate(a.y, b.y, t)};
}

IkValue interpolate(const IkValue& a, const IkValue& b, double t)
{
   // Like Spine: the numbers blend, the switches hold until the next key.
   IkValue result = a;
   result.mix = interpolate(a.mix, b.mix, t);
   result.softness = interpolate(a.softness, b.softness, t);
   return result;
}

AttachmentName interpolate(const AttachmentName& a, const AttachmentName&, double)
{
   return a;
}
