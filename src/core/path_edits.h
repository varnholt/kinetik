#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/project.h"

// Building paths and making chains of bones follow them. Every change keeps the animations and
// saved poses in step with the rig, as the other rig building changes do.

// A point of a path being drawn, with its two handles, in rig space of the setup pose.
struct PathPointPlacement
{
   Vec2 point;
   Vec2 handleBefore;
   Vec2 handleAfter;
};

// Adds a path through `points`: a slot under `parent` that shows it, and one bone per point
// under `parent` that the point and its handles follow. Moving, turning or keying such a bone
// reshapes the path, so a path is animated with the usual tools. Returns the path's slot.
int addPath(Project& project, int parent, const std::vector<PathPointPlacement>& points, bool isClosed);

// The slots that hold a path (in any skin), back to front.
std::vector<int> pathSlots(const Rig& rig);

// True when `slot` holds a path in any skin.
bool isPathSlot(const Rig& rig, int slot);

// The bones that carry the points of any path.
std::vector<int> pathPointBones(const Rig& rig);

// A tail or rope starting at `bone` that can follow the path of `pathSlot`: the bone, its only
// child (or, among several, the one that starts at its tip), that child's, and so on. Bones that carry path points are not part of it,
// and it ends above the bones the path hangs on, which would chase their own path.
std::vector<int> chainFrom(const Rig& rig, int bone, int pathSlot);

// Makes `chain` follow the path of `pathSlot`, from the path's start, each bone pointing at
// the next, spaced by their lengths. It runs before the IK and paths of bones hanging below the
// chain (legs on a body), so those solve where the chain has moved them. A chain that already
// follows a path switches to this one. Returns the path constraint.
int followPath(Project& project, const std::vector<int>& chain, int pathSlot);

// True if `bone` follows a path and bones below it follow too, so the chain can end at it.
bool canEndPathChainAt(const Rig& rig, int bone);

// Ends the chain that `bone` belongs to at `bone`: the bones below it stop following the path
// and hang on it as before, e.g. a head at the end of a neck.
void endPathChainAt(Rig& rig, int bone);

// Removes the path constraints `shouldRemove` picks, with their keys.
void removePathConstraints(Project& project, const std::function<bool(const PathConstraintData&)>& shouldRemove);

// Before `bone` is removed: chains lose it (an empty chain loses its constraint), and path
// vertices it carries follow `replacement` instead, staying where they are.
void detachPathsFromBone(Project& project, int bone, int replacement);

// After the bones were renumbered (`newIndex[old]`, -1 for none): chains and path vertices point
// at the same bones as before.
void renumberPathBones(Rig& rig, const std::vector<int>& newIndex);

// After the slots were renumbered (`newIndex[old]`, -1 for removed): constraints whose path is
// gone are removed, the others point at the same slot as before.
void renumberPathSlots(Project& project, const std::vector<int>& newIndex);

// Moves vertex `vertex` of the path `name` of `slot`, as `skin` shows it, to `target` (rig space,
// setup pose). Moving a point brings its handles along (a point with a bone of its own moves
// that bone); moving a handle turns the opposite one with it, so the curve stays smooth, unless
// `isCorner`.
void movePathVertex(Rig& rig, int slot, const std::string& name, int skin, int vertex, Vec2 target, bool isCorner);

// Stores the curve lengths of the path `name` of `slot`, as `skin` shows it, as the setup pose
// has them, which Spine reads for paths that are not constant speed.
void measurePath(Rig& rig, int slot, const std::string& name, int skin);
