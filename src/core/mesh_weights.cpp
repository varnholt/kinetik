#include "core/mesh_weights.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "core/mesh_binding.h"

namespace
{
constexpr int maximumBonesPerPoint = 4;
constexpr double smallestWeight = 0.02;  // lighter influences are dropped: they only cost time
// Auto weights fade with distance to a bone as 1 / (distance + softness) ^ power; the softness is
// this share of the picture's size, so the fade looks the same on small and large parts.
constexpr double softnessShare = 0.15;
constexpr double falloffPower = 3.0;
constexpr int smoothingPasses = 2;
constexpr double smoothingShare = 0.5;
// A bone runs through the picture when this share of the points along it lies inside the outline.
constexpr int bonePathSamples = 9;
constexpr double insideShareForBone = 1.0 / 3.0;

using Weights = std::map<int, double>;  // bone -> weight

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b)
{
   const Vec2 ab = b - a;
   const double lengthSquared = (ab.x * ab.x) + (ab.y * ab.y);
   const double t = (lengthSquared > 0) ? std::clamp((((p.x - a.x) * ab.x) + ((p.y - a.y) * ab.y)) / lengthSquared, 0.0, 1.0) : 0.0;
   return lengthOf(a + (ab * t) - p);
}

bool isInside(const std::vector<Vec2>& polygon, Vec2 p)
{
   bool inside = false;
   for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++)
   {
      const Vec2 a = polygon[i];
      const Vec2 b = polygon[j];
      if (((a.y > p.y) != (b.y > p.y)) && (p.x < (((b.x - a.x) * (p.y - a.y)) / (b.y - a.y)) + a.x))
      {
         inside = !inside;
      }
   }
   return inside;
}

// Bones that can carry mesh points: not the root (it holds the whole character) and not the IK
// targets (the hand or foot handles).
bool canCarryPoints(const Rig& rig, int bone)
{
   return (bone >= 0) && (rig.bones[bone].parent >= 0) && !rig.isIkTarget(bone);
}

std::vector<Weights> currentWeights(const Mesh& mesh)
{
   std::vector<Weights> weights(mesh.influences.size());
   for (size_t point = 0; point < mesh.influences.size(); ++point)
   {
      for (const BoneInfluence& influence : mesh.influences[point])
      {
         weights[point][influence.bone] += influence.weight;
      }
   }
   return weights;
}

// Keeps the heaviest bones of a point, drops tiny weights and scales the rest to add up to 1.
void tidy(Weights& weights)
{
   std::vector<std::pair<int, double>> sorted(weights.begin(), weights.end());
   std::ranges::sort(sorted, [](const auto& a, const auto& b) { return a.second > b.second; });
   if (sorted.size() > maximumBonesPerPoint)
   {
      sorted.resize(maximumBonesPerPoint);
   }
   double total = 0;
   for (const auto& [bone, weight] : sorted)
   {
      total += weight;
   }
   Weights kept;
   for (const auto& [bone, weight] : sorted)
   {
      if ((total > 0) && ((weight / total) >= smallestWeight))
      {
         kept[bone] = weight;
      }
   }
   if (kept.empty() && !sorted.empty())
   {
      kept[sorted.front().first] = 1;
   }
   double keptTotal = 0;
   for (const auto& [bone, weight] : kept)
   {
      keptTotal += weight;
   }
   for (auto& [bone, weight] : kept)
   {
      weight /= keptTotal;
   }
   weights = std::move(kept);
}

// Gives the mesh the new weights; every point keeps its place in the setup pose.
void bind(Mesh& mesh, const WorldPose& world, const std::vector<Vec2>& points, const std::vector<Weights>& weights)
{
   for (size_t point = 0; point < mesh.influences.size(); ++point)
   {
      std::vector<BoneInfluence> influences;
      for (const auto& [bone, weight] : weights[point])
      {
         influences.push_back({bone, world.bones[bone].inverse().apply(points[point]), weight});
      }
      if (!influences.empty())
      {
         mesh.influences[point] = std::move(influences);
      }
   }
}

std::vector<std::set<int>> neighbours(const Mesh& mesh)
{
   std::vector<std::set<int>> result(mesh.influences.size());
   for (size_t t = 0; (t + 2) < mesh.triangles.size(); t += 3)
   {
      for (int corner = 0; corner < 3; ++corner)
      {
         const int a = mesh.triangles[t + corner];
         const int b = mesh.triangles[t + ((corner + 1) % 3)];
         result[a].insert(b);
         result[b].insert(a);
      }
   }
   return result;
}

// Each point's weights moved `share` of the way towards the average of its neighbours'.
Weights smoothedAt(const std::vector<Weights>& weights, const std::set<int>& around, int point, double share)
{
   if (around.empty())
   {
      return weights[point];
   }
   Weights average;
   for (int other : around)
   {
      for (const auto& [bone, weight] : weights[other])
      {
         average[bone] += weight / static_cast<double>(around.size());
      }
   }
   Weights result;
   for (const auto& [bone, weight] : weights[point])
   {
      result[bone] += weight * (1 - share);
   }
   for (const auto& [bone, weight] : average)
   {
      result[bone] += weight * share;
   }
   return result;
}

// The bones that weigh on a part: its own, bones running through its outline, and the bone above
// when their joint lies inside it.
std::vector<int> bonesForPart(const Rig& rig, const WorldPose& world, int slot, const std::vector<Vec2>& outline)
{
   const int own = rig.slots[slot].bone;
   std::vector<int> bones{own};
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      if ((bone == own) || !canCarryPoints(rig, bone) || (rig.bones[bone].length <= 0))
      {
         continue;
      }
      int inside = 0;
      for (int i = 0; i < bonePathSamples; ++i)
      {
         const double along = rig.bones[bone].length * i / (bonePathSamples - 1);
         inside += isInside(outline, world.tip(bone, along)) ? 1 : 0;
      }
      if (inside >= (bonePathSamples * insideShareForBone))
      {
         bones.push_back(bone);
      }
   }
   const int above = rig.bones[own].parent;
   if (canCarryPoints(rig, above) && isInside(outline, world.origin(own)) && (std::ranges::find(bones, above) == bones.end()))
   {
      bones.push_back(above);
   }
   return bones;
}

double sizeOf(const std::vector<Vec2>& points)
{
   Vec2 low = points.front();
   Vec2 high = points.front();
   for (const Vec2& p : points)
   {
      low = {std::min(low.x, p.x), std::min(low.y, p.y)};
      high = {std::max(high.x, p.x), std::max(high.y, p.y)};
   }
   return lengthOf(high - low);
}

// The bone a point leans on when it is told to follow `bone` less and follows nothing else.
int fallbackBone(const Rig& rig, int slot, int bone)
{
   const int own = rig.slots[slot].bone;
   if (bone != own)
   {
      return own;
   }
   const int above = rig.bones[own].parent;
   return canCarryPoints(rig, above) ? above : -1;
}

// The point's weights with `bone` set to `weight` (0 to 1), the other bones sharing the rest as before.
Weights withWeight(const Weights& weights, int bone, double weight, int fallback)
{
   const double old = weights.contains(bone) ? weights.at(bone) : 0.0;
   const double othersBefore = 1.0 - old;
   Weights result;
   if (othersBefore <= smallestWeight)
   {
      if ((fallback < 0) || (fallback == bone))
      {
         return weights;  // nothing else to lean on
      }
      result[fallback] = 1.0 - weight;
   }
   else
   {
      for (const auto& [other, share] : weights)
      {
         if (other != bone)
         {
            result[other] = share * (1.0 - weight) / othersBefore;
         }
      }
   }
   result[bone] = weight;
   return result;
}

double brushFalloff(double distance, double radius)
{
   const double t = distance / radius;
   const double fade = 1.0 - (t * t);
   return (t < 1.0) ? (fade * fade) : 0.0;
}
}  // namespace

void autoWeights(const Rig& rig, int slot, Mesh& mesh)
{
   if (mesh.influences.empty())
   {
      return;
   }
   const WorldPose world = setupWorld(rig);
   const std::vector<Vec2> points = meshWorldPoints(mesh, world);
   const std::vector<Vec2> outline(points.begin(), points.begin() + std::max(0, std::min(mesh.hullLength, mesh.pointCount())));
   const std::vector<int> bones = bonesForPart(rig, world, slot, (outline.size() >= 3) ? outline : points);
   const double softness = std::max(1.0, sizeOf(points) * softnessShare);
   std::vector<Weights> weights(points.size());
   for (size_t point = 0; point < points.size(); ++point)
   {
      for (int bone : bones)
      {
         const double length = std::max(0.0, rig.bones[bone].length);
         const double distance = distanceToSegment(points[point], world.origin(bone), world.tip(bone, length));
         weights[point][bone] = 1.0 / std::pow(distance + softness, falloffPower);
      }
      tidy(weights[point]);
   }
   const std::vector<std::set<int>> around = neighbours(mesh);
   for (int pass = 0; pass < smoothingPasses; ++pass)
   {
      std::vector<Weights> smoothed(weights.size());
      for (size_t point = 0; point < weights.size(); ++point)
      {
         smoothed[point] = smoothedAt(weights, around[point], static_cast<int>(point), smoothingShare);
         tidy(smoothed[point]);
      }
      weights = std::move(smoothed);
   }
   bind(mesh, world, points, weights);
}

void paintWeights(const Rig& rig, int slot, Mesh& mesh, const WeightDab& dab)
{
   if ((dab.bone < 0) || (dab.bone >= static_cast<int>(rig.bones.size())) || (dab.radius <= 0))
   {
      return;
   }
   const WorldPose world = setupWorld(rig);
   const std::vector<Vec2> points = meshWorldPoints(mesh, world);
   const std::vector<Weights> before = currentWeights(mesh);
   const std::vector<std::set<int>> around = neighbours(mesh);
   std::vector<Weights> after = before;
   const int fallback = fallbackBone(rig, slot, dab.bone);
   for (size_t point = 0; point < points.size(); ++point)
   {
      const double change = dab.strength * brushFalloff(lengthOf(points[point] - dab.centre), dab.radius);
      if (change <= 0)
      {
         continue;
      }
      const Weights& weights = before[point];
      const double current = weights.contains(dab.bone) ? weights.at(dab.bone) : 0.0;
      switch (dab.brush)
      {
         case WeightBrush::More:
            after[point] = withWeight(weights, dab.bone, std::min(1.0, current + change), fallback);
            break;
         case WeightBrush::Less:
            after[point] = withWeight(weights, dab.bone, std::max(0.0, current - change), fallback);
            break;
         case WeightBrush::Smooth:
            after[point] = smoothedAt(before, around[point], static_cast<int>(point), std::min(1.0, change));
            break;
      }
      tidy(after[point]);
   }
   bind(mesh, world, points, after);
}

std::vector<double> weightsOf(const Mesh& mesh, int bone)
{
   std::vector<double> result;
   for (const auto& influences : mesh.influences)
   {
      double weight = 0;
      for (const BoneInfluence& influence : influences)
      {
         weight += (influence.bone == bone) ? influence.weight : 0.0;
      }
      result.push_back(weight);
   }
   return result;
}
