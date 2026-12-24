#pragma once

#include <string>
#include <vector>

#include "core/affine.h"
#include "core/animation.h"
#include "core/mesh.h"

// Paths, as in Spine: a curve drawn through points, each with a handle on either side, that a
// chain of bones (a tail, a rope) can follow. Path lines show only in the editor, never in the
// art.

// Where a path vertex sits relative to one bone, and how much that bone pulls on it.
struct VertexBinding
{
   int bone = 0;
   Vec2 position;  // in the bone's space
   double weight = 1;

   friend bool operator==(const VertexBinding&, const VertexBinding&) = default;
};

// One vertex of a path: either in the space of its slot's bone, or bound to bones (Spine's
// weighted vertices), so it follows each of them by its weight.
struct PathVertex
{
   Vec2 position;  // in the slot's bone space, when there are no bindings
   std::vector<VertexBinding> bindings;

   friend bool operator==(const PathVertex&, const PathVertex&) = default;
};

// Vertices per path point: the handle before it, the point, the handle after it.
constexpr int verticesPerPathPoint = 3;

// Spine's path attachment. Each point owns three vertices (see verticesPerPathPoint); an open
// path ignores the first point's handle before and the last point's handle after.
struct PathAttachment
{
   std::string name;
   bool closed = false;
   bool constantSpeed = true;         // bones are spread by real distance along the curve
   std::vector<PathVertex> vertices;  // every point's three vertices, in order
   std::vector<double> lengths;       // the length up to the end of each curve, for !constantSpeed
   std::string color;                 // the colour Spine draws it in, as rrggbbaa

   int pointCount() const
   {
      return static_cast<int>(vertices.size()) / verticesPerPathPoint;
   }

   // How many offsets a deform key of the path holds: one per plain vertex, one per binding of
   // a bound vertex (as Spine stores them).
   int influenceCount() const;

   friend bool operator==(const PathAttachment&, const PathAttachment&) = default;
};

enum class PathPositionMode
{
   Fixed,   // the position is a distance along the path
   Percent  // the position is a share of the path's length (0..1)
};

enum class PathSpacingMode
{
   Length,       // the gap is added to each bone's length
   Fixed,        // every gap is the spacing, whatever the bones' lengths
   Percent,      // every gap is a share of the path's length
   Proportional  // the bones share the path's length by their own lengths
};

enum class PathRotateMode
{
   Tangent,    // each bone turns along the curve where it sits
   Chain,      // each bone points at the next one's place
   ChainScale  // as Chain, and bones stretch to reach the next one
};

// The keyable settings of a path constraint.
struct PathValue
{
   double position = 0;
   double spacing = 0;
   PathMix mix;

   friend bool operator==(const PathValue&, const PathValue&) = default;
};

// Spine's path constraint: moves and turns `bones` (a chain, parent first) onto the path that
// the slot `target` shows.
struct PathConstraintData
{
   friend bool operator==(const PathConstraintData&, const PathConstraintData&) = default;

   std::string name;
   int order = 0;  // when it runs among all constraints (IK and paths), lowest first
   std::vector<int> bones;
   int target = 0;  // slot
   PathPositionMode positionMode = PathPositionMode::Percent;
   PathSpacingMode spacingMode = PathSpacingMode::Length;
   PathRotateMode rotateMode = PathRotateMode::Tangent;
   double offsetRotation = 0;  // degrees added to every bone's rotation
   PathValue setup;            // the values without animation
};

PathValue interpolate(const PathValue& a, const PathValue& b, double t);

// The bezier of a path between two of its points, in rig space.
struct PathCurve
{
   Vec2 start;
   Vec2 startHandle;
   Vec2 endHandle;
   Vec2 end;

   Vec2 at(double t) const;
};

// Each vertex of `path` in rig space: bound vertices follow their bones, the others `slotBone`.
// `offsets` (a deform key, Spine's "deform" of a path) push each vertex or binding first in its
// bone's space; offsets that do not fit the path are left out.
std::vector<Vec2>
pathWorldVertices(const PathAttachment& path, const std::vector<Affine>& bones, int slotBone, const VertexOffsets& offsets = {});

// The offsets that move vertex `vertex` of `path` from `from`, where it is on `bones`, to
// `target`, added to `offsets` (made full length first). A bound vertex keeps its bones' shares.
void pushPathVertexTo(
   const PathAttachment& path,
   const std::vector<Affine>& bones,
   int slotBone,
   int vertex,
   Vec2 from,
   Vec2 target,
   VertexOffsets& offsets
);

// True when `offsets` push vertex `vertex` of `path` anywhere.
bool isPathVertexPushed(const PathAttachment& path, const VertexOffsets& offsets, int vertex);

// The curves through the points of a path, from its world vertices; a closed path ends with the
// curve from its last point back to its first.
std::vector<PathCurve> pathCurves(const std::vector<Vec2>& worldVertices, bool isClosed);

// The length up to the end of each curve, measured the way Spine's runtime measures curves.
std::vector<double> cumulativeCurveLengths(const std::vector<PathCurve>& curves);
