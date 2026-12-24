#include "core/path_edits.h"

#include <algorithm>
#include <map>
#include <optional>

#include "core/path_attachments.h"
#include "core/rig_building.h"
#include "core/slot_edits.h"

namespace
{
constexpr const char* defaultPathName = "path";
constexpr const char* pathColor = "ff8819ff";  // the orange Spine draws paths in
constexpr const char* followSuffix = "_follow";
constexpr int pointVertexOffset = 1;  // a point's own vertex sits between its two handles

bool isNameTaken(const Rig& rig, const std::string& name)
{
   return (rig.findBone(name) >= 0) || (rig.findSlot(name) >= 0);
}

// A vertex in `bone`'s space at world position `world`, fully bound to it.
PathVertex boundVertex(const WorldPose& setup, int bone, Vec2 world)
{
   return {{}, {{bone, setup.bones[bone].inverse().apply(world), 1.0}}};
}

// True if `bone` hangs below a bone of `chain`, without being one of them.
bool hangsBelow(const Rig& rig, int bone, const std::vector<int>& chain)
{
   const bool isLink = std::ranges::find(chain, bone) != chain.end();
   return !isLink && std::ranges::any_of(chain, [&](int link) { return rig.isDescendant(bone, link); });
}

// The earliest order of the IK and path constraints that move bones hanging below `chain`
// (legs on a body), or nullopt. Those have to run after the chain has moved.
std::optional<int> firstOrderBelow(const Rig& rig, const std::vector<int>& chain)
{
   auto isBelow = [&](int bone) { return hangsBelow(rig, bone, chain); };
   std::optional<int> first;
   auto consider = [&first](int order) { first = first ? std::min(*first, order) : order; };
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      if (std::ranges::any_of(ik.bones, isBelow) || isBelow(ik.target))
      {
         consider(ik.order);
      }
   }
   for (const PathConstraintData& path : rig.pathConstraints)
   {
      if (std::ranges::any_of(path.bones, isBelow))
      {
         consider(path.order);
      }
   }
   return first;
}

// Moves every constraint from `order` on one step later, so a new one can run at `order`.
void makeRoomAtOrder(Rig& rig, int order)
{
   for (IkConstraintData& ik : rig.ikConstraints)
   {
      ik.order += (ik.order >= order) ? 1 : 0;
   }
   for (PathConstraintData& path : rig.pathConstraints)
   {
      path.order += (path.order >= order) ? 1 : 0;
   }
}

// The path `name` of `slot` as `skin` shows it (the skin's own, else the default one), to change.
PathAttachment* findPath(Rig& rig, int slot, const std::string& name, int skin)
{
   if ((skin >= 0) && (skin < static_cast<int>(rig.skins.size())))
   {
      std::vector<SkinPath>& own = rig.skins[skin].paths;
      const auto it = std::ranges::find_if(own, [&](const SkinPath& entry) { return (entry.slot == slot) && (entry.path.name == name); });
      if (it != own.end())
      {
         return &it->path;
      }
   }
   if ((slot < 0) || (slot >= static_cast<int>(rig.slots.size())))
   {
      return nullptr;
   }
   std::vector<PathAttachment>& paths = rig.slots[slot].paths;
   const auto it = std::ranges::find(paths, name, &PathAttachment::name);
   return (it == paths.end()) ? nullptr : &*it;
}

// Shifts a vertex by `delta` in rig space, whichever bones carry it (their weights add up to one).
void shiftVertex(const WorldPose& setup, int slotBone, PathVertex& vertex, Vec2 delta)
{
   if (vertex.bindings.empty())
   {
      vertex.position = vertex.position + setup.bones[slotBone].inverse().applyToDirection(delta);
      return;
   }
   for (VertexBinding& binding : vertex.bindings)
   {
      binding.position = binding.position + setup.bones[binding.bone].inverse().applyToDirection(delta);
   }
}

// The bone that carries the point `point` (its own vertex index) and both its handles alone,
// as `addPath` makes them, or -1. Moving that bone moves the point.
int pointBone(const Rig& rig, const PathAttachment& path, int point)
{
   const std::vector<VertexBinding>& own = path.vertices[point].bindings;
   if ((own.size() != 1) || (own[0].weight != 1.0))
   {
      return -1;
   }
   const int bone = own[0].bone;
   int uses = 0;
   forEachPath(
      rig,
      [&](int, const PathAttachment& other)
      {
         for (const PathVertex& v : other.vertices)
         {
            uses += static_cast<int>(std::ranges::count(v.bindings, bone, &VertexBinding::bone));
         }
      }
   );
   const bool carriesOnlyThisPoint = uses == verticesPerPathPoint;
   const bool carriesWholePoint = std::ranges::all_of(
      path.vertices.begin() + (point - pointVertexOffset),
      path.vertices.begin() + (point + pointVertexOffset + 1),
      [bone](const PathVertex& v) { return (v.bindings.size() == 1) && (v.bindings[0].bone == bone); }
   );
   return (carriesOnlyThisPoint && carriesWholePoint) ? bone : -1;
}

template <typename Value>
std::map<int, Value> withoutKey(const std::map<int, Value>& values, int removed)
{
   std::map<int, Value> result;
   for (const auto& [index, value] : values)
   {
      if (index != removed)
      {
         result[(index > removed) ? index - 1 : index] = value;
      }
   }
   return result;
}

void removePathConstraint(Project& project, int constraint)
{
   project.spine.rig.pathConstraints.erase(project.spine.rig.pathConstraints.begin() + constraint);
   for (Animation& animation : project.spine.animations)
   {
      animation.paths = withoutKey(animation.paths, constraint);
   }
   for (SavedPose& saved : project.poses)
   {
      if (constraint < static_cast<int>(saved.pose.paths.size()))
      {
         saved.pose.paths.erase(saved.pose.paths.begin() + constraint);
      }
   }
}

// How far a child may start from its parent's tip and still continue the chain, in pixels.
constexpr double tipTolerance = 0.5;

// The child that continues a chain from `bone`: its only child, or else the one child that
// starts at its tip (a body with fins or legs on the side), or -1.
int nextLink(const Rig& rig, int bone, const std::vector<int>& children)
{
   if (children.size() == 1)
   {
      return children.front();
   }
   const Vec2 tip{rig.bones[bone].length, 0};
   int atTip = -1;
   for (int child : children)
   {
      if (lengthOf(rig.bones[child].position - tip) <= tipTolerance)
      {
         if (atTip >= 0)
         {
            return -1;
         }
         atTip = child;
      }
   }
   return atTip;
}
}  // namespace

int addPath(Project& project, int parent, const std::vector<PathPointPlacement>& points, bool isClosed)
{
   Rig& rig = project.spine.rig;
   const std::string name = uniqueName(defaultPathName, [&rig](const std::string& n) { return isNameTaken(rig, n); });
   const WorldPose before = setupWorldWithoutIk(rig);
   const int firstBone = static_cast<int>(rig.bones.size());
   for (size_t i = 0; i < points.size(); ++i)
   {
      BoneData bone;
      bone.name = uniqueName(name + "_" + std::to_string(i + 1), [&rig](const std::string& n) { return isNameTaken(rig, n); });
      bone.parent = parent;
      bone.position = before.bones[parent].inverse().apply(points[i].point);
      bone.color = pathColor;
      appendBone(project, bone);
   }

   const WorldPose setup = setupWorldWithoutIk(rig);
   PathAttachment path;
   path.name = name;
   path.closed = isClosed;
   path.color = pathColor;
   for (size_t i = 0; i < points.size(); ++i)
   {
      const int bone = firstBone + static_cast<int>(i);
      path.vertices.push_back(boundVertex(setup, bone, points[i].handleBefore));
      path.vertices.push_back(boundVertex(setup, bone, points[i].point));
      path.vertices.push_back(boundVertex(setup, bone, points[i].handleAfter));
   }
   SlotData slot;
   slot.name = name;
   slot.bone = parent;
   slot.setupAttachment = name;
   slot.paths.push_back(path);
   const int added = addSlot(project, slot);
   measurePath(rig, added, name, defaultSkin);
   return added;
}

std::vector<int> pathSlots(const Rig& rig)
{
   std::vector<int> slots;
   forEachPath(
      rig,
      [&slots](int slot, const PathAttachment&)
      {
         if (std::ranges::find(slots, slot) == slots.end())
         {
            slots.push_back(slot);
         }
      }
   );
   std::ranges::sort(slots);
   return slots;
}

bool isPathSlot(const Rig& rig, int slot)
{
   bool isFound = false;
   forEachPath(rig, [&](int pathSlot, const PathAttachment&) { isFound = isFound || (pathSlot == slot); });
   return isFound;
}

std::vector<int> pathPointBones(const Rig& rig)
{
   std::vector<int> bones;
   forEachPath(
      rig,
      [&bones](int, const PathAttachment& path)
      {
         for (const PathVertex& vertex : path.vertices)
         {
            for (const VertexBinding& binding : vertex.bindings)
            {
               if (std::ranges::find(bones, binding.bone) == bones.end())
               {
                  bones.push_back(binding.bone);
               }
            }
         }
      }
   );
   return bones;
}

std::vector<int> chainFrom(const Rig& rig, int bone, int pathSlot)
{
   const std::vector<int> pointCarriers = pathPointBones(rig);
   std::vector<int> pathCarriers = pointCarriers;
   pathCarriers.push_back(rig.slots[pathSlot].bone);
   auto isLink = [&](int b)
   {
      const bool carriesPoints = std::ranges::find(pointCarriers, b) != pointCarriers.end();
      const bool carriesPath = std::ranges::any_of(pathCarriers, [&](int carrier) { return rig.isDescendant(carrier, b); });
      return !carriesPoints && !carriesPath;
   };
   std::vector<int> chain;
   for (int b = bone; (b >= 0) && isLink(b);)
   {
      chain.push_back(b);
      std::vector<int> children;
      for (int child = 0; child < static_cast<int>(rig.bones.size()); ++child)
      {
         if ((rig.bones[child].parent == b) && isLink(child))
         {
            children.push_back(child);
         }
      }
      b = nextLink(rig, b, children);
   }
   return chain;
}

int followPath(Project& project, const std::vector<int>& chain, int pathSlot)
{
   Rig& rig = project.spine.rig;
   removePathConstraints(
      project,
      [&chain](const PathConstraintData& c)
      { return std::ranges::any_of(c.bones, [&chain](int b) { return std::ranges::find(chain, b) != chain.end(); }); }
   );
   PathConstraintData constraint;
   constraint.name =
      uniqueName(rig.bones[chain.front()].name + followSuffix, [&rig](const std::string& n) { return rig.findPathConstraint(n) >= 0; });
   const std::optional<int> runBefore = firstOrderBelow(rig, chain);
   if (runBefore)
   {
      makeRoomAtOrder(rig, *runBefore);
   }
   constraint.order = runBefore.value_or(rig.nextConstraintOrder());
   constraint.bones = chain;
   constraint.target = pathSlot;
   constraint.rotateMode = PathRotateMode::Chain;
   rig.pathConstraints.push_back(constraint);
   for (SavedPose& saved : project.poses)
   {
      saved.pose.paths.push_back(constraint.setup);
   }
   return static_cast<int>(rig.pathConstraints.size()) - 1;
}

bool canEndPathChainAt(const Rig& rig, int bone)
{
   const int constraint = rig.pathConstraintContaining(bone);
   return (constraint >= 0) && (rig.pathConstraints[constraint].bones.back() != bone);
}

void endPathChainAt(Rig& rig, int bone)
{
   if (!canEndPathChainAt(rig, bone))
   {
      return;
   }
   std::vector<int>& chain = rig.pathConstraints[rig.pathConstraintContaining(bone)].bones;
   chain.erase(std::ranges::find(chain, bone) + 1, chain.end());
}

void removePathConstraints(Project& project, const std::function<bool(const PathConstraintData&)>& shouldRemove)
{
   const std::vector<PathConstraintData>& constraints = project.spine.rig.pathConstraints;
   for (int c = static_cast<int>(constraints.size()) - 1; c >= 0; --c)
   {
      if (shouldRemove(constraints[c]))
      {
         removePathConstraint(project, c);
      }
   }
}

void detachPathsFromBone(Project& project, int bone, int replacement)
{
   Rig& rig = project.spine.rig;
   for (PathConstraintData& constraint : rig.pathConstraints)
   {
      std::erase(constraint.bones, bone);
   }
   removePathConstraints(project, [](const PathConstraintData& c) { return c.bones.empty(); });
   const WorldPose setup = setupWorldWithoutIk(rig);
   forEachPath(
      rig,
      [&](int, PathAttachment& path)
      {
         for (PathVertex& vertex : path.vertices)
         {
            for (VertexBinding& binding : vertex.bindings)
            {
               if (binding.bone == bone)
               {
                  binding.position = setup.bones[replacement].inverse().apply(setup.bones[bone].apply(binding.position));
                  binding.bone = replacement;
               }
            }
         }
      }
   );
}

void renumberPathBones(Rig& rig, const std::vector<int>& newIndex)
{
   for (PathConstraintData& constraint : rig.pathConstraints)
   {
      for (int& bone : constraint.bones)
      {
         bone = newIndex[bone];
      }
      std::erase(constraint.bones, -1);
   }
   forEachPath(
      rig,
      [&](int, PathAttachment& path)
      {
         for (PathVertex& vertex : path.vertices)
         {
            for (VertexBinding& binding : vertex.bindings)
            {
               binding.bone = newIndex[binding.bone];
            }
            std::erase_if(vertex.bindings, [](const VertexBinding& b) { return b.bone < 0; });
         }
      }
   );
}

void renumberPathSlots(Project& project, const std::vector<int>& newIndex)
{
   removePathConstraints(project, [&newIndex](const PathConstraintData& c) { return newIndex[c.target] < 0; });
   for (PathConstraintData& constraint : project.spine.rig.pathConstraints)
   {
      constraint.target = newIndex[constraint.target];
   }
}

void movePathVertex(Rig& rig, int slot, const std::string& name, int skin, int vertex, Vec2 target, bool isCorner)
{
   PathAttachment* path = findPath(rig, slot, name, skin);
   if ((path == nullptr) || (vertex < 0) || (vertex >= static_cast<int>(path->vertices.size())))
   {
      return;
   }
   const int slotBone = rig.slots[slot].bone;
   const WorldPose setup = setupWorldWithoutIk(rig);
   const std::vector<Vec2> world = pathWorldVertices(*path, setup.bones, slotBone);
   const Vec2 delta = target - world[vertex];
   const int point = (vertex / verticesPerPathPoint) * verticesPerPathPoint + pointVertexOffset;
   const int carrier = pointBone(rig, *path, point);
   if ((vertex == point) && (carrier >= 0))
   {
      moveBone(rig, carrier, setup.origin(carrier) + delta);
   }
   else if (vertex == point)
   {
      for (int v = point - pointVertexOffset; v <= point + pointVertexOffset; ++v)
      {
         shiftVertex(setup, slotBone, path->vertices[v], delta);
      }
   }
   else
   {
      shiftVertex(setup, slotBone, path->vertices[vertex], delta);
      if (!isCorner)
      {
         // The opposite handle keeps its length and lines up with this one through the point.
         const int opposite = (2 * point) - vertex;
         const Vec2 away = world[point] - target;
         const double length = lengthOf(world[opposite] - world[point]);
         const double awayLength = lengthOf(away);
         if (awayLength > 0.0)
         {
            const Vec2 wanted = world[point] + away * (length / awayLength);
            shiftVertex(setup, slotBone, path->vertices[opposite], wanted - world[opposite]);
         }
      }
   }
   measurePath(rig, slot, name, skin);
}

void measurePath(Rig& rig, int slot, const std::string& name, int skin)
{
   PathAttachment* path = findPath(rig, slot, name, skin);
   if (path == nullptr)
   {
      return;
   }
   const WorldPose setup = setupWorldWithoutIk(rig);
   const std::vector<Vec2> world = pathWorldVertices(*path, setup.bones, rig.slots[slot].bone);
   path->lengths = cumulativeCurveLengths(pathCurves(world, path->closed));
   // Spine stores one length per point; an open path's last one repeats the whole length.
   if (!path->closed && !path->lengths.empty())
   {
      path->lengths.push_back(path->lengths.back());
   }
}
