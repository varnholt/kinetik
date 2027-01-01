#include "core/animation.h"

#include <cmath>

namespace
{
// Spine samples a bezier at ten even steps of the curve parameter and interpolates linearly in
// between; doing the same keeps every frame identical to the Spine runtimes.
constexpr int bezierSegments = 10;

// A cubic bezier from 0 to `end` with the inner control points p1 and p2.
double cubic(double p1, double p2, double end, double t)
{
   const double u = 1.0 - t;
   return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t * end;
}

// The height at time t (0..1) of a bezier starting at height 0 whose time handles are those of
// `handles`, sampled the way Spine does.
double bezierHeightAt(const std::array<double, 4>& handles, double t, double height1, double height2, double endHeight)
{
   double previousX = 0.0;
   double previousY = 0.0;
   for (int i = 1; i <= bezierSegments; ++i)
   {
      const double s = static_cast<double>(i) / bezierSegments;
      const double x = cubic(handles[0], handles[2], 1.0, s);
      const double y = cubic(height1, height2, endHeight, s);
      if ((x >= t) && (x > previousX))
      {
         return previousY + (t - previousX) / (x - previousX) * (y - previousY);
      }
      previousX = x;
      previousY = y;
   }
   return previousY;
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
   return bezierHeightAt(handles, t, handles[1], handles[3], 1.0);
}

double Curve::valueAt(double t, double from, double to) const
{
   const double eased = interpolate(from, to, progressAt(t));
   if ((type != CurveType::Bezier) || !hasValueOffsets())
   {
      return eased;
   }
   // A bezier is linear in its control heights, so the offsets add a curve of their own that
   // starts and ends at zero; Spine's absolute handles give the same sum.
   return eased + bezierHeightAt(handles, std::clamp(t, 0.0, 1.0), valueOffsets[0], valueOffsets[1], 0.0);
}

bool Curve::hasValueOffsets() const
{
   return (valueOffsets[0] != 0.0) || (valueOffsets[1] != 0.0);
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

double frameAtPosition(const Animation& animation, double position)
{
   const double last = static_cast<double>(animation.frameCount - 1);
   const double playFrames = static_cast<double>(animation.playbackFrames().size());
   switch (animation.loopMode)
   {
      case LoopMode::Loop:
         return std::fmod(position, playFrames);
      case LoopMode::PingPong:
      {
         const double inRound = std::fmod(position, playFrames);
         return (inRound <= last) ? inRound : (playFrames - inRound);
      }
      case LoopMode::Once:
         break;
   }
   return std::min(position, last);
}

double interpolate(double a, double b, double t)
{
   return a + (b - a) * t;
}

Vec2 interpolate(Vec2 a, Vec2 b, double t)
{
   return {interpolate(a.x, b.x, t), interpolate(a.y, b.y, t)};
}

double interpolateKeys(const Key<double>& from, const Key<double>& to, double t)
{
   return from.curve.valueAt(t, from.value, to.value);
}

Vec2 interpolateKeys(const Key<Vec2>& from, const Key<Vec2>& to, double t)
{
   return {from.curve.valueAt(t, from.value.x, to.value.x), curveOfY(from).valueAt(t, from.value.y, to.value.y)};
}

IkValue interpolate(const IkValue& a, const IkValue& b, double t)
{
   // Like Spine: the numbers blend, the switches hold until the next key.
   IkValue result = a;
   result.mix = interpolate(a.mix, b.mix, t);
   result.softness = interpolate(a.softness, b.softness, t);
   return result;
}

PathMix interpolate(const PathMix& a, const PathMix& b, double t)
{
   return {interpolate(a.rotate, b.rotate, t), interpolate(a.x, b.x, t), interpolate(a.y, b.y, t)};
}

SliderValue interpolate(const SliderValue& a, const SliderValue& b, double t)
{
   return {interpolate(a.frame, b.frame, t), interpolate(a.mix, b.mix, t)};
}

TransformMix interpolate(const TransformMix& a, const TransformMix& b, double t)
{
   return {
      interpolate(a.rotate, b.rotate, t),
      interpolate(a.x, b.x, t),
      interpolate(a.y, b.y, t),
      interpolate(a.scaleX, b.scaleX, t),
      interpolate(a.scaleY, b.scaleY, t),
      interpolate(a.shearY, b.shearY, t),
   };
}

AttachmentName interpolate(const AttachmentName& a, const AttachmentName&, double)
{
   return a;
}
