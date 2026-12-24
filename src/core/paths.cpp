#include "core/paths.h"

#include <cmath>

namespace
{
// Spine measures a curve with forward differences over four even steps; these are the step
// sizes' powers that its runtime folds into constants (1/4, 1/16 * 3, 1/64 * 6).
constexpr double quarterStep = 0.75;
constexpr double secondDifference = 0.1875;
constexpr double thirdDifference = 0.09375;
constexpr double oneSixth = 1.0 / 6.0;
constexpr int measureSteps = 4;
constexpr double pushEpsilon = 1e-6;  // shorter offsets leave a vertex where it was

// How many offsets of a deform key belong to `vertex`.
int influencesOf(const PathVertex& vertex)
{
   return vertex.bindings.empty() ? 1 : static_cast<int>(vertex.bindings.size());
}

// The index of the first offset of vertex `vertex` in a deform key of `path`.
int firstInfluence(const PathAttachment& path, int vertex)
{
   int index = 0;
   for (int v = 0; v < vertex; ++v)
   {
      index += influencesOf(path.vertices[v]);
   }
   return index;
}
}  // namespace

PathValue interpolate(const PathValue& a, const PathValue& b, double t)
{
   return {interpolate(a.position, b.position, t), interpolate(a.spacing, b.spacing, t), interpolate(a.mix, b.mix, t)};
}

Vec2 PathCurve::at(double t) const
{
   const double u = 1.0 - t;
   const double uu = u * u;
   const double tt = t * t;
   return start * (uu * u) + startHandle * (3.0 * uu * t) + endHandle * (3.0 * u * tt) + end * (tt * t);
}

int PathAttachment::influenceCount() const
{
   return firstInfluence(*this, static_cast<int>(vertices.size()));
}

std::vector<Vec2>
pathWorldVertices(const PathAttachment& path, const std::vector<Affine>& bones, int slotBone, const VertexOffsets& offsets)
{
   const bool isPushed = static_cast<int>(offsets.size()) == path.influenceCount();
   size_t influence = 0;
   auto pushed = [&](Vec2 position) { return isPushed ? position + offsets[influence++] : position; };
   std::vector<Vec2> world;
   world.reserve(path.vertices.size());
   for (const PathVertex& vertex : path.vertices)
   {
      if (vertex.bindings.empty())
      {
         world.push_back(bones[slotBone].apply(pushed(vertex.position)));
         continue;
      }
      Vec2 sum;
      for (const VertexBinding& binding : vertex.bindings)
      {
         sum = sum + bones[binding.bone].apply(pushed(binding.position)) * binding.weight;
      }
      world.push_back(sum);
   }
   return world;
}

void pushPathVertexTo(
   const PathAttachment& path,
   const std::vector<Affine>& bones,
   int slotBone,
   int vertex,
   Vec2 from,
   Vec2 target,
   VertexOffsets& offsets
)
{
   offsets.resize(path.influenceCount());
   const Vec2 push = target - from;
   const PathVertex& pushed = path.vertices[vertex];
   int index = firstInfluence(path, vertex);
   if (pushed.bindings.empty())
   {
      offsets[index] = offsets[index] + bones[slotBone].inverse().applyToDirection(push);
      return;
   }
   // Each bone moves its share by the same amount, so the weighted sum moves by `push` exactly.
   for (const VertexBinding& binding : pushed.bindings)
   {
      offsets[index] = offsets[index] + bones[binding.bone].inverse().applyToDirection(push);
      ++index;
   }
}

bool isPathVertexPushed(const PathAttachment& path, const VertexOffsets& offsets, int vertex)
{
   if (static_cast<int>(offsets.size()) != path.influenceCount())
   {
      return false;
   }
   const int first = firstInfluence(path, vertex);
   for (int i = first; i < first + influencesOf(path.vertices[vertex]); ++i)
   {
      if (lengthOf(offsets[i]) > pushEpsilon)
      {
         return true;
      }
   }
   return false;
}

std::vector<PathCurve> pathCurves(const std::vector<Vec2>& worldVertices, bool isClosed)
{
   std::vector<PathCurve> curves;
   const size_t points = worldVertices.size() / verticesPerPathPoint;
   const size_t count = isClosed ? points : ((points > 0) ? points - 1 : 0);
   for (size_t i = 0; i < count; ++i)
   {
      const size_t from = i * verticesPerPathPoint;
      const size_t to = ((i + 1) % points) * verticesPerPathPoint;
      curves.push_back({worldVertices[from + 1], worldVertices[from + 2], worldVertices[to], worldVertices[to + 1]});
   }
   return curves;
}

std::vector<double> cumulativeCurveLengths(const std::vector<PathCurve>& curves)
{
   std::vector<double> lengths;
   double total = 0;
   for (const PathCurve& curve : curves)
   {
      const Vec2 p0 = curve.start;
      const Vec2 p1 = curve.startHandle;
      const Vec2 p2 = curve.endHandle;
      const Vec2 p3 = curve.end;
      const Vec2 second = (p0 - p1 * 2.0 + p2) * secondDifference;
      const Vec2 third = ((p1 - p2) * 3.0 - p0 + p3) * thirdDifference;
      Vec2 acceleration = second * 2.0 + third;
      Vec2 step = (p1 - p0) * quarterStep + second + third * oneSixth;
      for (int i = 0; i < measureSteps; ++i)
      {
         total += lengthOf(step);
         step = step + acceleration;
         acceleration = acceleration + third;
      }
      lengths.push_back(total);
   }
   return lengths;
}
