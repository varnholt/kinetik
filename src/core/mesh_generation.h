#pragma once

#include <optional>
#include <vector>

#include "core/affine.h"
#include "core/image.h"

// Cutting a picture into triangles: an outline around its drawn pixels, points inside, and
// triangles between them that are as even as possible (Delaunay), so it bends smoothly.

// Triangles on a picture: points in image pixels (y down), the outline points first and in order.
struct MeshLayout
{
   std::vector<Vec2> points;
   std::vector<int> triangles;  // three point indices each
   int hullLength = 0;
};

// How finely a picture is cut: 0 gives a few large triangles, 1 many small ones.
constexpr double defaultMeshDetail = 0.4;

// A layout whose outline hugs the drawn (not transparent) pixels with a small margin, so every
// drawn pixel is covered, with points spread inside it. A picture without drawn pixels gets its
// rectangle.
MeshLayout generateMeshLayout(const Image& image, double detail);

// Triangles between `points`, whose first `hullLength` points are the outline in order and the
// others lie inside it; nullopt when the outline crosses itself. Points outside the outline stay
// out of the triangles.
std::optional<std::vector<int>> triangulate(const std::vector<Vec2>& points, int hullLength);
