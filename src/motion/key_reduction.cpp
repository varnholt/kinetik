#include "motion/key_reduction.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace
{
// The tolerance at no detail and at full detail.
constexpr double coarsestToleranceDegrees = 6.0;
constexpr double finestToleranceDegrees = 0.1;

// A slight pull of the fitted control points towards a straight line, so a stretch with one or
// two samples between its keys still gets sensible handles.
constexpr double straightLinePull = 1e-3;
// Progress handles further out than this make a curve that is hard to edit by hand; such a
// stretch eases through value offsets instead.
constexpr double lowestProgressHandle = -1.0;
constexpr double highestProgressHandle = 2.0;
// Below this change between two keys (in value units), progress handles cannot shape a curve.
constexpr double smallestChange = 1e-6;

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
// A sampled channel split into its components: one for a turn, x and y for a move.
using Components = std::vector<std::vector<double>>;

Components componentsOf(std::span<const double> samples)
{
   return {std::vector<double>(samples.begin(), samples.end())};
}

Components componentsOf(std::span<const Vec2> samples)
{
   Components components(2);
   for (const Vec2& sample : samples)
   {
      components[0].push_back(sample.x);
      components[1].push_back(sample.y);
   }
   return components;
}

// The cubic bezier weights of the two inner control points at time t.
std::array<double, 2> innerWeights(double t)
{
   const double u = 1.0 - t;
   return {3.0 * t * u * u, 3.0 * t * t * u};
}

// The control heights of the bezier from values[first] to values[last], time handles at the
// thirds, that follow the samples between them best (least squares).
std::array<double, 2> fitControlHeights(const std::vector<double>& values, int first, int last)
{
   const double from = values[static_cast<size_t>(first)];
   const double to = values[static_cast<size_t>(last)];
   const std::array<double, 2> straight{from + (to - from) / 3.0, from + 2.0 * (to - from) / 3.0};
   double a11 = straightLinePull;
   double a12 = 0.0;
   double a22 = straightLinePull;
   double r1 = straightLinePull * straight[0];
   double r2 = straightLinePull * straight[1];
   for (int i = first + 1; i < last; ++i)
   {
      const double t = static_cast<double>(i - first) / static_cast<double>(last - first);
      const auto [w1, w2] = innerWeights(t);
      const double ends = from * std::pow(1.0 - t, 3) + to * std::pow(t, 3);
      const double rest = values[static_cast<size_t>(i)] - ends;
      a11 += w1 * w1;
      a12 += w1 * w2;
      a22 += w2 * w2;
      r1 += w1 * rest;
      r2 += w2 * rest;
   }
   const double determinant = a11 * a22 - a12 * a12;
   return {(r1 * a22 - r2 * a12) / determinant, (a11 * r2 - a12 * r1) / determinant};
}

// The curve from `from` to `to` through the given control heights: progress handles where they
// stay in an editable range, else value offsets on a straight progress.
Curve curveThrough(double from, double to, const std::array<double, 2>& heights)
{
   const double change = to - from;
   const std::array<double, 2> straight{1.0 / 3.0, 2.0 / 3.0};
   if (std::abs(change) > smallestChange)
   {
      const std::array<double, 2> progress{(heights[0] - from) / change, (heights[1] - from) / change};
      const auto isEditable = [](double handle) { return (handle >= lowestProgressHandle) && (handle <= highestProgressHandle); };
      if (isEditable(progress[0]) && isEditable(progress[1]))
      {
         return {CurveType::Bezier, {straight[0], progress[0], straight[1], progress[1]}};
      }
   }
   Curve curve{CurveType::Bezier, {straight[0], straight[0], straight[1], straight[1]}};
   curve.valueOffsets = {heights[0] - (from + change * straight[0]), heights[1] - (from + change * straight[1])};
   return curve;
}

// The curves (one per component) of the stretch from sample `first` to `last`, and how far the
// samples between them stray at worst.
struct SpanFit
{
   std::vector<Curve> curves;
   double worst = 0.0;
   int worstSample = -1;
};

SpanFit measure(const Components& components, int first, int last, std::vector<Curve> curves)
{
   SpanFit fit{std::move(curves)};
   for (int i = first + 1; i < last; ++i)
   {
      const double t = static_cast<double>(i - first) / static_cast<double>(last - first);
      double squared = 0.0;
      for (size_t c = 0; c < components.size(); ++c)
      {
         const std::vector<double>& values = components[c];
         const double curveValue = fit.curves[c].valueAt(t, values[static_cast<size_t>(first)], values[static_cast<size_t>(last)]);
         squared += std::pow(values[static_cast<size_t>(i)] - curveValue, 2);
      }
      const double error = std::sqrt(squared);
      if (error > fit.worst)
      {
         fit.worst = error;
         fit.worstSample = i;
      }
   }
   return fit;
}

// A straight line where it is close enough, else the best eased curve.
SpanFit fitSpan(const Components& components, int first, int last, double tolerance)
{
   SpanFit straight = measure(components, first, last, std::vector<Curve>(components.size()));
   if (straight.worst <= tolerance)
   {
      return straight;
   }
   std::vector<Curve> curves;
   for (const std::vector<double>& values : components)
   {
      curves.push_back(
         curveThrough(values[static_cast<size_t>(first)], values[static_cast<size_t>(last)], fitControlHeights(values, first, last))
      );
   }
   return measure(components, first, last, std::move(curves));
}

// Douglas-Peucker with curves: split a stretch at its worst sample until every stretch's curve
// fits, then drop each key whose neighbours one curve can join.
std::vector<int> easedKeyFrames(const Components& components, double tolerance)
{
   const int count = static_cast<int>(components.front().size());
   std::vector<int> frames{0, count - 1};
   std::vector<std::pair<int, int>> spans{{0, count - 1}};
   while (!spans.empty())
   {
      const auto [first, last] = spans.back();
      spans.pop_back();
      const SpanFit fit = fitSpan(components, first, last, tolerance);
      if ((fit.worstSample >= 0) && (fit.worst > tolerance))
      {
         frames.push_back(fit.worstSample);
         spans.push_back({first, fit.worstSample});
         spans.push_back({fit.worstSample, last});
      }
   }
   std::ranges::sort(frames);
   for (size_t k = 1; k + 1 < frames.size();)
   {
      if (fitSpan(components, frames[k - 1], frames[k + 1], tolerance).worst <= tolerance)
      {
         frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(k));
      }
      else
      {
         ++k;
      }
   }
   return frames;
}

template <typename Value>
Keys<Value> easedKeysOf(std::span<const Value> samples, double tolerance)
{
   Keys<Value> keys;
   if (samples.empty())
   {
      return keys;
   }
   if (samples.size() == 1)
   {
      keys.push_back({0, samples.front()});
      return keys;
   }
   const Components components = componentsOf(samples);
   const std::vector<int> frames = easedKeyFrames(components, tolerance);
   for (size_t k = 0; k < frames.size(); ++k)
   {
      Key<Value> key{frames[k], samples[static_cast<size_t>(frames[k])]};
      if (k + 1 < frames.size())
      {
         const SpanFit fit = fitSpan(components, frames[k], frames[k + 1], tolerance);
         key.curve = fit.curves[0];
         if ((fit.curves.size() > 1) && (fit.curves[1] != fit.curves[0]))
         {
            key.curveY = fit.curves[1];
         }
      }
      keys.push_back(key);
   }
   return keys;
}
}  // namespace

Keys<double> easedKeys(std::span<const double> samples, double tolerance)
{
   return easedKeysOf(samples, tolerance);
}

Keys<Vec2> easedKeys(std::span<const Vec2> samples, double tolerance)
{
   return easedKeysOf(samples, tolerance);
}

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
