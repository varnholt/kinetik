#include "motion/key_reduction.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
// The tolerance at no detail and at full detail.
constexpr double coarsestToleranceDegrees = 6.0;
constexpr double finestToleranceDegrees = 0.1;

double distanceBetween(double a, double b)
{
   return std::abs(a - b);
}

double distanceBetween(Vec2 a, Vec2 b)
{
   return lengthOf(a - b);
}

double blend(double a, double b, double t)
{
   return a + (b - a) * t;
}

Vec2 blend(Vec2 a, Vec2 b, double t)
{
   return a + (b - a) * t;
}

// Douglas-Peucker on the frame grid: split a span at its worst sample until every span fits.
template <typename Value>
std::vector<int> keepWithin(std::span<const Value> samples, double tolerance)
{
   const int count = static_cast<int>(samples.size());
   if (count <= 2)
   {
      std::vector<int> all(static_cast<size_t>(count));
      for (int i = 0; i < count; ++i)
      {
         all[static_cast<size_t>(i)] = i;
      }
      return all;
   }
   std::vector<bool> isKept(samples.size(), false);
   isKept.front() = true;
   isKept.back() = true;
   std::vector<std::pair<int, int>> spans{{0, count - 1}};
   while (!spans.empty())
   {
      const auto [first, last] = spans.back();
      spans.pop_back();
      double worst = 0;
      int worstFrame = -1;
      for (int i = first + 1; i < last; ++i)
      {
         const double t = static_cast<double>(i - first) / static_cast<double>(last - first);
         const double error = distanceBetween(samples[i], blend(samples[first], samples[last], t));
         if (error > worst)
         {
            worst = error;
            worstFrame = i;
         }
      }
      if ((worstFrame >= 0) && (worst > tolerance))
      {
         isKept[static_cast<size_t>(worstFrame)] = true;
         spans.push_back({first, worstFrame});
         spans.push_back({worstFrame, last});
      }
   }
   std::vector<int> frames;
   for (int i = 0; i < count; ++i)
   {
      if (isKept[static_cast<size_t>(i)])
      {
         frames.push_back(i);
      }
   }
   return frames;
}
}  // namespace

std::vector<int> framesToKeep(std::span<const double> samples, double tolerance)
{
   return keepWithin(samples, tolerance);
}

std::vector<int> framesToKeep(std::span<const Vec2> samples, double tolerance)
{
   return keepWithin(samples, tolerance);
}

double toleranceDegrees(double detail)
{
   const double clamped = std::clamp(detail, 0.0, 1.0);
   return coarsestToleranceDegrees * std::pow(finestToleranceDegrees / coarsestToleranceDegrees, clamped);
}

std::vector<int> framesOfChange(std::span<const IkValue> samples)
{
   std::vector<int> frames;
   for (size_t frame = 0; frame < samples.size(); ++frame)
   {
      if ((frame == 0) || (samples[frame] != samples[frame - 1]) || (frame + 1 == samples.size()))
      {
         frames.push_back(static_cast<int>(frame));
      }
   }
   return frames;
}
