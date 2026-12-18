#include "core/mesh.h"

#include <algorithm>

void normalizeWeights(std::vector<BoneInfluence>& influences)
{
   double total = 0;
   for (const BoneInfluence& influence : influences)
   {
      total += influence.weight;
   }
   for (BoneInfluence& influence : influences)
   {
      influence.weight = (total > 0) ? (influence.weight / total) : (1.0 / static_cast<double>(influences.size()));
   }
}

int Mesh::influenceCount() const
{
   int count = 0;
   for (const auto& point : influences)
   {
      count += static_cast<int>(point.size());
   }
   return count;
}

VertexOffsets interpolate(const VertexOffsets& a, const VertexOffsets& b, double t)
{
   // An empty list means no push at all, so it blends like zeros of the other's length.
   const size_t count = std::max(a.size(), b.size());
   VertexOffsets result(count);
   for (size_t i = 0; i < count; ++i)
   {
      const Vec2 from = (i < a.size()) ? a[i] : Vec2{};
      const Vec2 to = (i < b.size()) ? b[i] : Vec2{};
      result[i] = from + (to - from) * t;
   }
   return result;
}
