#include "core/animation.h"

#include <cmath>

namespace
{
constexpr int bezierSolveSteps = 24;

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

   // Find the curve parameter whose x equals t (x is monotonic for handles in 0..1).
   double low = 0.0;
   double high = 1.0;
   for (int i = 0; i < bezierSolveSteps; ++i)
   {
      const double mid = 0.5 * (low + high);
      if (cubic(handles[0], handles[2], mid) < t)
      {
         low = mid;
      }
      else
      {
         high = mid;
      }
   }
   return cubic(handles[1], handles[3], 0.5 * (low + high));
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
   for (const auto& [bone, timelines] : bones)
   {
      for (const auto& k : timelines.rotate)
      {
         last = std::max(last, k.frame);
      }
      for (const auto& k : timelines.translate)
      {
         last = std::max(last, k.frame);
      }
      for (const auto& k : timelines.scale)
      {
         last = std::max(last, k.frame);
      }
   }
   for (const auto& [slot, keys] : attachments)
   {
      for (const auto& k : keys)
      {
         last = std::max(last, k.frame);
      }
   }
   for (const auto& [constraint, keys] : ik)
   {
      for (const auto& k : keys)
      {
         last = std::max(last, k.frame);
      }
   }
   return last;
}

bool Animation::hasKeyAt(int frame) const
{
   auto has = [frame](const auto& keys) { return std::ranges::any_of(keys, [frame](const auto& k) { return k.frame == frame; }); };
   for (const auto& [bone, timelines] : bones)
   {
      if (has(timelines.rotate) || has(timelines.translate) || has(timelines.scale))
      {
         return true;
      }
   }
   for (const auto& [slot, keys] : attachments)
   {
      if (has(keys))
      {
         return true;
      }
   }
   for (const auto& [constraint, keys] : ik)
   {
      if (has(keys))
      {
         return true;
      }
   }
   return false;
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
   return {interpolate(a.mix, b.mix, t), a.bendPositive};
}

AttachmentName interpolate(const AttachmentName& a, const AttachmentName&, double)
{
   return a;
}
