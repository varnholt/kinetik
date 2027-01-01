#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/affine.h"

// A picture that bends: the image is cut into triangles whose corners (points) follow bones, as
// Spine's mesh attachment does. Each point follows one bone or blends several (weights).

// One bone a mesh point follows: where the point sits in that bone's space in the setup pose, and
// how strongly it follows that bone. The weights of a point add up to 1.
struct BoneInfluence
{
   int bone = 0;
   Vec2 position;
   double weight = 1;

   friend bool operator==(const BoneInfluence&, const BoneInfluence&) = default;
};

// Scales the weights of one point so they add up to 1 (equal shares if they are all 0).
void normalizeWeights(std::vector<BoneInfluence>& influences);

struct Mesh
{
   // Per point: where it sits on the image, from 0 to 1 across, y down (Spine's "uvs").
   std::vector<Vec2> uvs;
   // Per point: the bones it follows.
   std::vector<std::vector<BoneInfluence>> influences;
   // Three point indices per triangle.
   std::vector<int> triangles;
   // The first `hullLength` points are the outline, in order around it; the others lie inside.
   int hullLength = 0;
   // Spine's editor-only edges (pairs of point indices times two), kept so a file round-trips.
   std::vector<int> edges;
   // The detail (0 to 1) the picture was cut at; empty when points were placed by hand or the mesh
   // came from a file, so cutting it again would lose them.
   std::optional<double> detail;

   int pointCount() const
   {
      return static_cast<int>(uvs.size());
   }

   // How many bone influences all points have together: the length of a deform key.
   int influenceCount() const;

   friend bool operator==(const Mesh&, const Mesh&) = default;
};

// A skin's part that shares another part's mesh with a picture of its own (Spine's linked mesh):
// an outfit's sleeve bends exactly like the default sleeve.
struct MeshLink
{
   std::string skin;    // the skin the shared mesh is in
   std::string parent;  // the attachment that owns the mesh
   bool usesParentDeforms = true;
   std::string slot;  // the slot the shared mesh is in (Spine 4.3); empty: the same slot

   friend bool operator==(const MeshLink&, const MeshLink&) = default;
};

// How far each point of a mesh or path is pushed on one frame: one offset per bone influence, in that
// bone's space (Spine's deform key). Empty means not pushed at all.
using VertexOffsets = std::vector<Vec2>;

VertexOffsets interpolate(const VertexOffsets& a, const VertexOffsets& b, double t);

// The mesh or path a deform timeline pushes: an attachment of a slot in a skin, by names as in Spine.
struct DeformTarget
{
   friend bool operator==(const DeformTarget&, const DeformTarget&) = default;

   std::string skin;
   int slot = 0;
   std::string attachment;

   friend auto operator<=>(const DeformTarget&, const DeformTarget&) = default;
};
