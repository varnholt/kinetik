#include "core/clipping.h"

#include <algorithm>
#include <cstddef>
#include <optional>

#include "core/mesh_generation.h"

namespace
{
double cross(Vec2 a, Vec2 b, Vec2 p)
{
   return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
}

// The outline cut into counter-clockwise triangles; a crossing outline gives none.
std::vector<std::array<Vec2, 3>> outlineTriangles(const std::vector<Vec2>& outline)
{
   const std::optional<std::vector<int>> indices = triangulate(outline, static_cast<int>(outline.size()));
   std::vector<std::array<Vec2, 3>> triangles;
   if (!indices)
   {
      return triangles;
   }
   for (size_t i = 0; (i + 2) < indices->size(); i += 3)
   {
      std::array<Vec2, 3> t{outline[(*indices)[i]], outline[(*indices)[i + 1]], outline[(*indices)[i + 2]]};
      if (cross(t[0], t[1], t[2]) < 0)
      {
         std::swap(t[1], t[2]);
      }
      triangles.push_back(t);
   }
   return triangles;
}

TexturedPoint between(const TexturedPoint& a, const TexturedPoint& b, double t)
{
   return {a.position + ((b.position - a.position) * t), a.uv + ((b.uv - a.uv) * t)};
}

// Sutherland-Hodgman: the part of `polygon` on the inner side of each edge of the convex `clip`.
std::vector<TexturedPoint> clippedPolygon(std::vector<TexturedPoint> polygon, const std::array<Vec2, 3>& clip)
{
   for (size_t e = 0; (e < clip.size()) && !polygon.empty(); ++e)
   {
      const Vec2 a = clip[e];
      const Vec2 b = clip[(e + 1) % clip.size()];
      std::vector<TexturedPoint> kept;
      for (size_t i = 0; i < polygon.size(); ++i)
      {
         const TexturedPoint& from = polygon[i];
         const TexturedPoint& to = polygon[(i + 1) % polygon.size()];
         const double fromSide = cross(a, b, from.position);
         const double toSide = cross(a, b, to.position);
         if (fromSide >= 0)
         {
            kept.push_back(from);
         }
         if ((fromSide >= 0) != (toSide >= 0))
         {
            kept.push_back(between(from, to, fromSide / (fromSide - toSide)));
         }
      }
      polygon = std::move(kept);
   }
   return polygon;
}
}  // namespace

std::vector<Vec2> clippingOutline(const ClippingAttachment& clipping, const WorldPose& world)
{
   std::vector<Vec2> outline;
   outline.reserve(clipping.points.size());
   for (const auto& influences : clipping.points)
   {
      Vec2 sum;
      for (const BoneInfluence& influence : influences)
      {
         if ((influence.bone >= 0) && (influence.bone < static_cast<int>(world.bones.size())))
         {
            sum = sum + (world.bones[influence.bone].apply(influence.position) * influence.weight);
         }
      }
      outline.push_back(sum);
   }
   return outline;
}

std::vector<std::vector<Vec2>> clipOutlines(const Rig& rig, const Pose& pose, const WorldPose& world, const DrawOrder& order)
{
   std::vector<std::vector<Vec2>> outlines(order.size());
   const ClippingAttachment* active = nullptr;
   std::vector<Vec2> activeOutline;
   for (size_t i = 0; i < order.size(); ++i)
   {
      const int slot = order[i];
      const size_t s = static_cast<size_t>(slot);
      const AttachmentName& shown = (s < pose.attachments.size()) ? pose.attachments[s] : AttachmentName{};
      const ClippingAttachment* clipping = shown ? rig.findClipping(slot, *shown) : nullptr;
      if (clipping != nullptr)
      {
         // The mask's own slot draws nothing and does not end a mask.
         if ((active == nullptr) && (clipping->points.size() >= 3))
         {
            active = clipping;
            activeOutline = clippingOutline(*clipping, world);
         }
         continue;
      }
      if (active != nullptr)
      {
         outlines[i] = activeOutline;
         if (active->endSlot == slot)
         {
            active = nullptr;
         }
      }
   }
   return outlines;
}

bool isInsideOutline(const std::vector<Vec2>& outline, Vec2 point)
{
   bool isInside = false;
   for (size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++)
   {
      const Vec2 a = outline[i];
      const Vec2 b = outline[j];
      if (((a.y > point.y) != (b.y > point.y)) && (point.x < (((b.x - a.x) * (point.y - a.y)) / (b.y - a.y)) + a.x))
      {
         isInside = !isInside;
      }
   }
   return isInside;
}

std::vector<TexturedTriangle> clippedTriangles(const std::vector<Vec2>& outline, const std::vector<TexturedTriangle>& triangles)
{
   if (outline.empty())
   {
      return triangles;
   }
   std::vector<TexturedTriangle> result;
   const std::vector<std::array<Vec2, 3>> pieces = outlineTriangles(outline);
   for (const TexturedTriangle& triangle : triangles)
   {
      for (const std::array<Vec2, 3>& piece : pieces)
      {
         const std::vector<TexturedPoint> polygon = clippedPolygon({triangle.begin(), triangle.end()}, piece);
         for (size_t i = 1; (i + 1) < polygon.size(); ++i)
         {
            result.push_back({polygon[0], polygon[i], polygon[i + 1]});
         }
      }
   }
   return result;
}
