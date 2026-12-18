#pragma once

#include <string>

#include "core/image.h"
#include "core/mesh.h"
#include "core/project.h"

// Building and changing a part's mesh, as Rig mode does it, and keying pushed mesh points.
// Positions are in rig space of the setup pose unless said otherwise.

// The attachment `name` of `slot` as `skin` shows it, to change: the skin's own, else the default.
RegionAttachment* shownAttachment(Rig& rig, int slot, const std::string& name, int skin);

// A mesh cut from `image` (see generateMeshLayout), placed exactly where `placement` draws the
// image as a whole picture, every point following `bone`.
Mesh meshFromPicture(const RegionAttachment& placement, const Image& image, int bone, double detail);

// Makes the part bend: cuts its picture into a mesh with weights to the bones near it. A part
// that already has a mesh is cut again at `detail`; its deform keys carry over. Linked parts in
// other skins follow.
void makeBendable(Project& project, int slot, RegionAttachment& attachment, double detail);

// Makes the part a plain picture again; its deform keys go.
void makeRigid(Project& project, int slot, RegionAttachment& attachment);

// Where on the picture (0..1, y down) the mesh shows the setup-pose rig point `point`: inside a
// triangle exactly, outside by extending the nearest triangle.
Vec2 pictureSpotAt(const Rig& rig, const Mesh& mesh, Vec2 point);

// Moves point `index` to `target` and slides it over the picture, so the picture stays where it is
// and only the triangles change; `before` is the mesh as the drag started.
void movePointOnPicture(const Rig& rig, Mesh& mesh, const Mesh& before, int index, Vec2 target);

// Adds an inner point at `target` with the weights of the points around it; -1 (and no change)
// when `target` is not on the mesh.
int addPoint(const Rig& rig, Mesh& mesh, Vec2 target);

// Removes a point; false (and no change) when the outline would be left with fewer than three.
bool removePoint(const Rig& rig, Mesh& mesh, int index);

// After `slot`'s mesh `name` changed from `before` to `after` (points added, removed or moved,
// weights changed, cut again): every deform key of it is rebuilt for the new points, pushing each
// spot of the picture as before.
void carryDeformKeys(Project& project, int slot, const std::string& name, const Mesh& before, const Mesh& after);

// Renames a skin in the deform keys and mesh links that name it.
void renameSkinOfMeshes(Project& project, const std::string& from, const std::string& to);
