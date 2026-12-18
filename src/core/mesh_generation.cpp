#include "core/mesh_generation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace
{
constexpr uint8_t drawnAlpha = 8;  // fainter pixels count as transparent
// At detail 0 the outline may stray this share of the picture's short side from the pixels, and
// inner points are this far apart; at detail 1 the outline keeps within a pixel. The short side,
// not the long one: a long thin part (a tail, a whisker) needs points all along it to bend.
constexpr double coarseOutlineShare = 0.08;
constexpr double coarseSpacingShare = 0.35;
constexpr double fineSpacingShare = 0.05;
constexpr double finestOutlineTolerance = 1.0;
constexpr double smallestSpacing = 4.0;
// Inner points keep this share of their spacing away from the outline, so no sliver triangles form.
constexpr double outlineClearance = 0.5;
constexpr int simplifyAttempts = 4;  // each one halves the tolerance when pixels were left out
constexpr double geometryEpsilon = 1e-9;
constexpr int maximumFlips = 200000;
const double hexRowFactor = std::sqrt(3.0) / 2.0;

double cross(Vec2 a, Vec2 b, Vec2 c)
{
   return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
}

double signedArea(const std::vector<Vec2>& polygon)
{
   double area = 0;
   for (size_t i = 0; i < polygon.size(); ++i)
   {
      const Vec2 a = polygon[i];
      const Vec2 b = polygon[(i + 1) % polygon.size()];
      area += (a.x * b.y) - (b.x * a.y);
   }
   return area / 2;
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

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b)
{
   const Vec2 ab = b - a;
   const double lengthSquared = (ab.x * ab.x) + (ab.y * ab.y);
   const double t = (lengthSquared > 0) ? std::clamp((((p.x - a.x) * ab.x) + ((p.y - a.y) * ab.y)) / lengthSquared, 0.0, 1.0) : 0.0;
   return lengthOf(a + (ab * t) - p);
}

double distanceToOutline(const std::vector<Vec2>& polygon, Vec2 p)
{
   double nearest = std::numeric_limits<double>::max();
   for (size_t i = 0; i < polygon.size(); ++i)
   {
      nearest = std::min(nearest, distanceToSegment(p, polygon[i], polygon[(i + 1) % polygon.size()]));
   }
   return nearest;
}

// --- the drawn pixels ------------------------------------------------------------------------

struct Mask
{
   int width = 0;
   int height = 0;
   std::vector<bool> isSet;

   bool at(int x, int y) const
   {
      return (x >= 0) && (y >= 0) && (x < width) && (y < height) && isSet[static_cast<size_t>(y) * width + x];
   }
};

Mask drawnPixels(const Image& image)
{
   Mask mask{image.width, image.height, std::vector<bool>(image.pixels.size())};
   for (size_t i = 0; i < image.pixels.size(); ++i)
   {
      mask.isSet[i] = image.pixels[i].a >= drawnAlpha;
   }
   return mask;
}

// Every pixel within `radius` (a square) of a set pixel, inside the image.
Mask dilated(const Mask& mask, int radius)
{
   Mask rows{mask.width, mask.height, std::vector<bool>(mask.isSet.size())};
   for (int y = 0; y < mask.height; ++y)
   {
      for (int x = 0; x < mask.width; ++x)
      {
         bool isNear = false;
         for (int dx = -radius; (dx <= radius) && !isNear; ++dx)
         {
            isNear = mask.at(x + dx, y);
         }
         rows.isSet[static_cast<size_t>(y) * mask.width + x] = isNear;
      }
   }
   Mask result{mask.width, mask.height, std::vector<bool>(mask.isSet.size())};
   for (int y = 0; y < mask.height; ++y)
   {
      for (int x = 0; x < mask.width; ++x)
      {
         bool isNear = false;
         for (int dy = -radius; (dy <= radius) && !isNear; ++dy)
         {
            isNear = rows.at(x, y + dy);
         }
         result.isSet[static_cast<size_t>(y) * mask.width + x] = isNear;
      }
   }
   return result;
}

// --- the outline ---------------------------------------------------------------------------

using Corner = std::pair<int, int>;

// The borders of the set pixels as closed loops along pixel edges, each set pixel on the same
// side, so outer borders have a positive area and holes a negative one.
std::vector<std::vector<Vec2>> borderLoops(const Mask& mask)
{
   std::multimap<Corner, Corner> edges;
   for (int y = 0; y < mask.height; ++y)
   {
      for (int x = 0; x < mask.width; ++x)
      {
         if (!mask.at(x, y))
         {
            continue;
         }
         if (!mask.at(x, y - 1))
         {
            edges.insert({{x, y}, {x + 1, y}});
         }
         if (!mask.at(x + 1, y))
         {
            edges.insert({{x + 1, y}, {x + 1, y + 1}});
         }
         if (!mask.at(x, y + 1))
         {
            edges.insert({{x + 1, y + 1}, {x, y + 1}});
         }
         if (!mask.at(x - 1, y))
         {
            edges.insert({{x, y + 1}, {x, y}});
         }
      }
   }
   std::vector<std::vector<Vec2>> loops;
   while (!edges.empty())
   {
      const Corner start = edges.begin()->first;
      Corner at = start;
      std::vector<Vec2> loop;
      while (true)
      {
         const auto next = edges.find(at);
         if (next == edges.end())
         {
            break;
         }
         loop.push_back({static_cast<double>(at.first), static_cast<double>(at.second)});
         at = next->second;
         edges.erase(next);
         if (at == start)
         {
            break;
         }
      }
      if (loop.size() >= 3)
      {
         loops.push_back(std::move(loop));
      }
   }
   return loops;
}

// Douglas-Peucker on an open polyline from `first` to `last` (inclusive), keeping the points that
// stray more than `tolerance`.
void simplifyRun(const std::vector<Vec2>& points, size_t first, size_t last, double tolerance, std::vector<bool>& keep)
{
   double farthest = 0;
   size_t index = first;
   for (size_t i = first + 1; i < last; ++i)
   {
      const double d = distanceToSegment(points[i], points[first], points[last]);
      if (d > farthest)
      {
         farthest = d;
         index = i;
      }
   }
   if (farthest > tolerance)
   {
      keep[index] = true;
      simplifyRun(points, first, index, tolerance, keep);
      simplifyRun(points, index, last, tolerance, keep);
   }
}

std::vector<Vec2> simplifiedLoop(const std::vector<Vec2>& loop, double tolerance)
{
   // Split at the point farthest from the first one, then simplify both halves.
   size_t far = 0;
   for (size_t i = 1; i < loop.size(); ++i)
   {
      if (lengthOf(loop[i] - loop[0]) > lengthOf(loop[far] - loop[0]))
      {
         far = i;
      }
   }
   std::vector<Vec2> closed = loop;
   closed.push_back(loop.front());
   std::vector<bool> keep(closed.size(), false);
   keep[0] = true;
   keep[far] = true;
   simplifyRun(closed, 0, far, tolerance, keep);
   simplifyRun(closed, far, closed.size() - 1, tolerance, keep);
   std::vector<Vec2> result;
   for (size_t i = 0; i < loop.size(); ++i)
   {
      if (keep[i])
      {
         result.push_back(loop[i]);
      }
   }
   return result;
}

bool coversPixels(const std::vector<Vec2>& polygon, const Mask& drawn)
{
   for (int y = 0; y < drawn.height; ++y)
   {
      for (int x = 0; x < drawn.width; ++x)
      {
         if (drawn.at(x, y) && !isInside(polygon, {x + 0.5, y + 0.5}))
         {
            return false;
         }
      }
   }
   return true;
}

// The convex hull of the corners of all set pixels: covers them, whatever their shape.
std::vector<Vec2> convexHull(const Mask& mask)
{
   std::vector<Vec2> points;
   for (int y = 0; y < mask.height; ++y)
   {
      for (int x = 0; x < mask.width; ++x)
      {
         if (mask.at(x, y))
         {
            for (const auto& [dx, dy] : std::array<std::pair<int, int>, 4>{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}})
            {
               points.push_back({static_cast<double>(x + dx), static_cast<double>(y + dy)});
            }
         }
      }
   }
   std::ranges::sort(points, [](Vec2 a, Vec2 b) { return (a.x < b.x) || ((a.x == b.x) && (a.y < b.y)); });
   points.erase(std::unique(points.begin(), points.end()), points.end());
   std::vector<Vec2> hull(points.size() * 2);
   size_t k = 0;
   for (const Vec2& p : points)
   {
      while ((k >= 2) && (cross(hull[k - 2], hull[k - 1], p) <= 0))
      {
         --k;
      }
      hull[k++] = p;
   }
   for (size_t i = points.size() - 1, lower = k + 1; i-- > 0;)
   {
      while ((k >= lower) && (cross(hull[k - 2], hull[k - 1], points[i]) <= 0))
      {
         --k;
      }
      hull[k++] = points[i];
   }
   hull.resize((k > 1) ? (k - 1) : k);
   return hull;
}

std::vector<Vec2> rectangle(int width, int height)
{
   const double w = width;
   const double h = height;
   return {{0, 0}, {w, 0}, {w, h}, {0, h}};
}

// The outline around the drawn pixels: the border of the largest blob, grown a little and
// simplified; the convex hull when that leaves drawn pixels out (several blobs).
std::vector<Vec2> outlineOf(const Image& image, double tolerance)
{
   const Mask drawn = drawnPixels(image);
   if (std::ranges::none_of(drawn.isSet, [](bool isSet) { return isSet; }))
   {
      return rectangle(image.width, image.height);
   }
   for (int attempt = 0; attempt < simplifyAttempts; ++attempt)
   {
      // Simplifying cuts corners by up to the tolerance; growing by more keeps the pixels inside.
      const int margin = static_cast<int>(std::ceil(tolerance)) + 1;
      const std::vector<std::vector<Vec2>> loops = borderLoops(dilated(drawn, margin));
      const auto largest = std::ranges::max_element(loops, {}, [](const std::vector<Vec2>& loop) { return signedArea(loop); });
      if (largest != loops.end())
      {
         std::vector<Vec2> outline = simplifiedLoop(*largest, tolerance);
         if ((outline.size() >= 3) && coversPixels(outline, drawn))
         {
            return outline;
         }
      }
      tolerance /= 2;
   }
   return convexHull(drawn);
}

// The outline with long edges split into pieces no longer than `spacing`, so a long thin part
// gets points along it and can bend anywhere.
std::vector<Vec2> withSplitEdges(const std::vector<Vec2>& outline, double spacing)
{
   std::vector<Vec2> result;
   for (size_t i = 0; i < outline.size(); ++i)
   {
      const Vec2 from = outline[i];
      const Vec2 to = outline[(i + 1) % outline.size()];
      const int pieces = std::max(1, static_cast<int>(std::ceil(lengthOf(to - from) / spacing)));
      for (int piece = 0; piece < pieces; ++piece)
      {
         result.push_back(from + ((to - from) * (static_cast<double>(piece) / pieces)));
      }
   }
   return result;
}

// Points on rows half a spacing apart in x every other row (a hexagonal grid), inside the
// outline and clear of it.
std::vector<Vec2> innerPoints(const std::vector<Vec2>& outline, double spacing, int width, int height)
{
   std::vector<Vec2> points;
   const double rowStep = spacing * hexRowFactor;
   int row = 0;
   for (double y = rowStep / 2; y < height; y += rowStep, ++row)
   {
      const double shift = ((row % 2) == 0) ? (spacing / 2) : spacing;
      for (double x = shift; x < width; x += spacing)
      {
         const Vec2 p{x, y};
         if (isInside(outline, p) && (distanceToOutline(outline, p) >= spacing * outlineClearance))
         {
            points.push_back(p);
         }
      }
   }
   return points;
}

// --- triangulation ---------------------------------------------------------------------------

using Triangle = std::array<int, 3>;

bool isInTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c)
{
   return (cross(a, b, p) >= -geometryEpsilon) && (cross(b, c, p) >= -geometryEpsilon) && (cross(c, a, p) >= -geometryEpsilon);
}

// Ear clipping: the outline (counter-clockwise) cut into triangles, or nullopt if it crosses itself.
std::optional<std::vector<Triangle>> clipEars(const std::vector<Vec2>& points, std::vector<int> polygon)
{
   std::vector<Triangle> triangles;
   while (polygon.size() > 3)
   {
      const size_t count = polygon.size();
      bool hasClipped = false;
      for (size_t i = 0; (i < count) && !hasClipped; ++i)
      {
         const int a = polygon[(i + count - 1) % count];
         const int b = polygon[i];
         const int c = polygon[(i + 1) % count];
         if (cross(points[a], points[b], points[c]) <= geometryEpsilon)
         {
            continue;
         }
         const bool isEar = std::ranges::none_of(
            polygon,
            [&](int other)
            { return (other != a) && (other != b) && (other != c) && isInTriangle(points[other], points[a], points[b], points[c]); }
         );
         if (isEar)
         {
            triangles.push_back({a, b, c});
            polygon.erase(polygon.begin() + static_cast<long>(i));
            hasClipped = true;
         }
      }
      if (!hasClipped)
      {
         return std::nullopt;
      }
   }
   if (cross(points[polygon[0]], points[polygon[1]], points[polygon[2]]) > geometryEpsilon)
   {
      triangles.push_back({polygon[0], polygon[1], polygon[2]});
   }
   return triangles;
}

// Splits the triangles `point` lies in (one inside, two on an edge) at it.
void insertPoint(const std::vector<Vec2>& points, int point, std::vector<Triangle>& triangles)
{
   const Vec2 p = points[point];
   std::vector<Triangle> result;
   bool isPlaced = false;
   for (const Triangle& t : triangles)
   {
      const std::array<double, 3> sides{
         cross(points[t[1]], points[t[2]], p), cross(points[t[2]], points[t[0]], p), cross(points[t[0]], points[t[1]], p)
      };
      const bool isIn = std::ranges::all_of(sides, [](double side) { return side >= -geometryEpsilon; });
      const int onEdges = static_cast<int>(std::ranges::count_if(sides, [](double side) { return std::abs(side) <= geometryEpsilon; }));
      if (!isIn || (onEdges >= 2))  // outside, or on a corner: nothing to split
      {
         result.push_back(t);
         continue;
      }
      isPlaced = true;
      for (int corner = 0; corner < 3; ++corner)
      {
         if (std::abs(sides[corner]) > geometryEpsilon)
         {
            Triangle part = t;
            part[corner] = point;
            result.push_back(part);
         }
      }
   }
   if (isPlaced)
   {
      triangles = std::move(result);
   }
}

bool isInCircle(Vec2 a, Vec2 b, Vec2 c, Vec2 d)
{
   const double ax = a.x - d.x;
   const double ay = a.y - d.y;
   const double bx = b.x - d.x;
   const double by = b.y - d.y;
   const double cx = c.x - d.x;
   const double cy = c.y - d.y;
   const double determinant = (((ax * ax) + (ay * ay)) * ((bx * cy) - (cx * by))) - (((bx * bx) + (by * by)) * ((ax * cy) - (cx * ay))) +
                              (((cx * cx) + (cy * cy)) * ((ax * by) - (bx * ay)));
   return determinant > geometryEpsilon;
}

// Flips the shared edge of two triangles whose corners lie in each other's circle, until none
// do (Lawson). Outline edges belong to one triangle only, so they stay.
void makeDelaunay(const std::vector<Vec2>& points, std::vector<Triangle>& triangles)
{
   for (int flips = 0; flips < maximumFlips; ++flips)
   {
      std::map<std::pair<int, int>, std::pair<int, int>> owners;  // edge (low, high) -> triangle, its corner opposite
      bool hasFlipped = false;
      for (int t = 0; (t < static_cast<int>(triangles.size())) && !hasFlipped; ++t)
      {
         for (int corner = 0; (corner < 3) && !hasFlipped; ++corner)
         {
            const int a = triangles[t][(corner + 1) % 3];
            const int b = triangles[t][(corner + 2) % 3];
            const std::pair<int, int> edge{std::min(a, b), std::max(a, b)};
            const auto other = owners.find(edge);
            if (other == owners.end())
            {
               owners[edge] = {t, corner};
               continue;
            }
            const int c = triangles[t][corner];
            const int d = triangles[other->second.first][other->second.second];
            // Triangle (c, a, b) is counter-clockwise; d lies across edge a-b.
            const bool isConvex =
               (cross(points[c], points[a], points[d]) > geometryEpsilon) && (cross(points[d], points[b], points[c]) > geometryEpsilon);
            if (isConvex && isInCircle(points[c], points[a], points[b], points[d]))
            {
               triangles[t] = {c, a, d};
               triangles[other->second.first] = {d, b, c};
               hasFlipped = true;
            }
         }
      }
      if (!hasFlipped)
      {
         return;
      }
   }
}
}  // namespace

std::optional<std::vector<int>> triangulate(const std::vector<Vec2>& points, int hullLength)
{
   if ((hullLength < 3) || (hullLength > static_cast<int>(points.size())))
   {
      return std::nullopt;
   }
   std::vector<int> polygon(hullLength);
   std::vector<Vec2> outline(hullLength);
   for (int i = 0; i < hullLength; ++i)
   {
      polygon[i] = i;
      outline[i] = points[i];
   }
   if (signedArea(outline) < 0)
   {
      std::ranges::reverse(polygon);
   }
   std::optional<std::vector<Triangle>> triangles = clipEars(points, polygon);
   if (!triangles)
   {
      return std::nullopt;
   }
   for (int point = hullLength; point < static_cast<int>(points.size()); ++point)
   {
      insertPoint(points, point, *triangles);
   }
   makeDelaunay(points, *triangles);
   std::vector<int> flat;
   for (const Triangle& t : *triangles)
   {
      flat.insert(flat.end(), t.begin(), t.end());
   }
   return flat;
}

MeshLayout generateMeshLayout(const Image& image, double detail)
{
   MeshLayout layout;
   if (image.isEmpty())
   {
      return layout;
   }
   detail = std::clamp(detail, 0.0, 1.0);
   const double shortSide = std::min(image.width, image.height);
   const double tolerance = std::max(finestOutlineTolerance, shortSide * coarseOutlineShare * (1.0 - detail));
   const double spacing = std::max(smallestSpacing, shortSide * (coarseSpacingShare + ((fineSpacingShare - coarseSpacingShare) * detail)));
   layout.points = withSplitEdges(outlineOf(image, tolerance), spacing);
   layout.hullLength = static_cast<int>(layout.points.size());
   for (const Vec2& p : innerPoints(layout.points, spacing, image.width, image.height))
   {
      layout.points.push_back(p);
   }
   std::optional<std::vector<int>> triangles = triangulate(layout.points, layout.hullLength);
   if (!triangles)
   {
      // A simplified outline that touches itself: the plain rectangle always works.
      layout.points = rectangle(image.width, image.height);
      layout.hullLength = static_cast<int>(layout.points.size());
      triangles = triangulate(layout.points, layout.hullLength);
   }
   layout.triangles = std::move(*triangles);
   return layout;
}
