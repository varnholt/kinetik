#include "core/rig_building.h"

#include <algorithm>
#include <functional>
#include <map>
#include <numeric>
#include <optional>
#include <vector>

#include "core/mesh_binding.h"
#include "core/path_edits.h"
#include "core/slider_edits.h"
#include "core/slot_edits.h"
#include "core/sway.h"
#include "core/transform_constraint_edits.h"

namespace
{
constexpr double minimumBoneLength = 1e-3;
// A pivot this close to its picture's middle (in picture pixels) has no side of the picture yet.
constexpr double pivotInMiddleDistance = 0.5;
// A bone tip this close to where its picture puts it still follows the picture (rig units).
constexpr double followsPictureDistance = 0.01;
// A child joint continues a bone when it lies ahead of the bone's pivot by at least this share of
// the bone's length, and at most this share of the length beside the bone's line.
constexpr double continuingAheadShare = 0.5;
constexpr double continuingBesideShare = 0.25;
// Below this, the three joints of a limb lie on one line and the bend has no side yet.
constexpr double straightLimbTolerance = 1e-6;
constexpr const char* defaultPartName = "part";
constexpr const char* defaultBoneName = "bone";
constexpr const char* rootBoneName = "root";
constexpr const char* limbTargetSuffix = "_target";
constexpr const char* limbConstraintSuffix = "_ik";
constexpr const char* limbTargetColor = "ff3f00ff";  // the orange Spine draws IK targets in

struct Transform
{
   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
};

// The position, rotation and scale an affine transform without shear is made of.
Transform decompose(const Affine& m)
{
   const double scaleX = std::hypot(m.a, m.c);
   const double scaleY = (scaleX > 0.0) ? m.determinant() / scaleX : 0.0;
   return {{m.tx, m.ty}, directionDegrees({m.a, m.c}), {scaleX, scaleY}};
}

void setBoneLocal(BoneData& bone, const Affine& local)
{
   const Transform t = decompose(local);
   bone.position = t.position;
   bone.rotation = t.rotation;
   bone.scale = t.scale;
}

// Gives `bone` the setup transform that puts it at `world` below a parent at `parent`, taking
// from the parent only what its transform mode lets it inherit.
void setBoneFromWorld(BoneData& bone, const Affine& parent, const Affine& world)
{
   const BoneLocal local = boneLocalFromWorld(bone.transform, parent, world);
   bone.position = local.position;
   bone.rotation = local.rotation;
   bone.scale = local.scale;
   bone.shear = local.shear;
}

Affine attachmentLocal(const RegionAttachment& attachment)
{
   return Affine::fromTransform(attachment.position, attachment.rotation, attachment.scale);
}

void setAttachmentLocal(RegionAttachment& attachment, const Affine& local)
{
   const Transform t = decompose(local);
   attachment.position = t.position;
   attachment.rotation = t.rotation;
   attachment.scale = t.scale;
}

Affine parentWorld(const Rig& rig, const WorldPose& world, int bone)
{
   const int parent = rig.bones[bone].parent;
   return (parent < 0) ? Affine{} : world.bones[parent];
}

// A world transform at `origin` turned to `degrees`, with the scale `like` has.
Affine worldAt(Vec2 origin, double degrees, const Affine& like)
{
   const Transform t = decompose(like);
   return Affine::fromTransform(origin, degrees, t.scale);
}

// Gives `bone` the setup world transform `newWorld`; its images and child bones keep theirs.
void setBoneWorld(Rig& rig, int bone, const Affine& newWorld)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Affine keepInPlace = newWorld.inverse() * world.bones[bone];
   for (size_t child = 0; child < rig.bones.size(); ++child)
   {
      if (rig.bones[child].parent == bone)
      {
         setBoneFromWorld(rig.bones[child], newWorld, world.bones[child]);
      }
   }
   for (SlotData& slot : rig.slots)
   {
      if (slot.bone != bone)
      {
         continue;
      }
      for (RegionAttachment& attachment : slot.attachments)
      {
         setAttachmentLocal(attachment, keepInPlace * attachmentLocal(attachment));
      }
   }
   keepMeshPointsInPlace(rig, bone, keepInPlace);
   setBoneFromWorld(rig.bones[bone], parentWorld(rig, world, bone), newWorld);
}

// A name no bone and no part has yet: a part and its own bone share it.
std::string uniquePartName(const Rig& rig, const std::string& base)
{
   return uniqueName(
      base.empty() ? std::string(defaultPartName) : base,
      [&rig](const std::string& name) { return (rig.findBone(name) >= 0) || (rig.findSlot(name) >= 0); }
   );
}

// The picture a part shows on its own bone (the bone named like the part), or nothing.
const RegionAttachment* ownPicture(const Rig& rig, int bone)
{
   const int slot = rig.findSlot(rig.bones[bone].name);
   if ((slot < 0) || (rig.slots[slot].bone != bone))
   {
      return nullptr;
   }
   const SlotData& part = rig.slots[slot];
   const auto it = std::ranges::find(part.attachments, part.setupAttachment, &RegionAttachment::name);
   return (it == part.attachments.end()) ? nullptr : &*it;
}

// Where the bone of a part ends while it follows its picture: from `pivot` straight up, down or
// sideways (as the picture is drawn) towards the picture's middle, to the picture's edge. A
// head turning at the neck points up through the head, an arm turning at the shoulder down to
// the cuff. With the pivot in the middle, a tall picture points down like a hanging limb and a
// wide one up like a head or a hip. Nothing when the bone shows no picture of its own.
std::optional<Vec2> pictureTip(const Rig& rig, const WorldPose& world, int bone, Vec2 pivot)
{
   const RegionAttachment* picture = ownPicture(rig, bone);
   if (picture == nullptr)
   {
      return std::nullopt;
   }
   const Affine pictureWorld = world.bones[bone] * attachmentLocal(*picture);
   const Vec2 local = pictureWorld.inverse().apply(pivot);  // from the picture's middle
   const double halfWidth = picture->width / 2.0;
   const double halfHeight = picture->height / 2.0;
   const bool isCentred = lengthOf(local) < pivotInMiddleDistance;
   Vec2 tip;
   if (isCentred)
   {
      tip = {local.x, (picture->height >= picture->width) ? -halfHeight : halfHeight};
   }
   else if (std::abs(local.x) > std::abs(local.y))
   {
      tip = {(local.x > 0) ? -halfWidth : halfWidth, local.y};
   }
   else
   {
      tip = {local.x, (local.y > 0) ? -halfHeight : halfHeight};
   }
   return pictureWorld.apply(tip);
}

// The child of `bone` that continues it, as the forearm continues the upper arm and the head
// the torso: a joint ahead of the bone and close to its line (a shoulder beside the torso does
// not continue it). Of several, the one nearest the bone's tip; -1 when none does.
int continuingChild(const Rig& rig, const WorldPose& world, int bone)
{
   const Vec2 origin = world.origin(bone);
   const Vec2 tip = world.tip(bone, rig.bones[bone].length);
   const double length = lengthOf(tip - origin);
   if (length <= minimumBoneLength)
   {
      return -1;
   }
   const Vec2 along = (tip - origin) * (1.0 / length);
   int best = -1;
   double bestDistance = 0;
   for (size_t child = 0; child < rig.bones.size(); ++child)
   {
      if (rig.bones[child].parent != bone)
      {
         continue;
      }
      const Vec2 joint = world.origin(static_cast<int>(child)) - origin;
      const double ahead = (joint.x * along.x) + (joint.y * along.y);
      const double beside = std::abs((joint.x * along.y) - (joint.y * along.x));
      const bool continues = (ahead >= continuingAheadShare * length) && (beside <= continuingBesideShare * length);
      const double distance = lengthOf(world.origin(static_cast<int>(child)) - tip);
      if (continues && ((best < 0) || (distance < bestDistance)))
      {
         best = static_cast<int>(child);
         bestDistance = distance;
      }
   }
   return best;
}

// --- keeping animations and saved poses in step with the rig's lists ------------------------

// For each old index its new one, or -1 when it is gone. `order` lists old indices in new order.
std::vector<int> newIndices(const std::vector<int>& order, size_t oldCount)
{
   std::vector<int> result(oldCount, -1);
   for (size_t i = 0; i < order.size(); ++i)
   {
      result[order[i]] = static_cast<int>(i);
   }
   return result;
}

template <typename Value>
std::vector<Value> reordered(const std::vector<Value>& values, const std::vector<int>& order)
{
   std::vector<Value> result;
   result.reserve(order.size());
   for (int old : order)
   {
      result.push_back(values[old]);
   }
   return result;
}

template <typename Value>
std::map<int, Value> withNewKeys(const std::map<int, Value>& values, const std::vector<int>& newIndex)
{
   std::map<int, Value> result;
   for (const auto& [old, value] : values)
   {
      if (newIndex[old] >= 0)
      {
         result[newIndex[old]] = value;
      }
   }
   return result;
}

// Puts the bones in `order` (old indices; a bone left out is removed). Anything that pointed at
// a removed bone must have been moved off it before.
void reorderBones(Project& project, const std::vector<int>& order)
{
   Rig& rig = project.spine.rig;
   const std::vector<int> newIndex = newIndices(order, rig.bones.size());
   renumberMeshBones(rig, newIndex);
   rig.bones = reordered(rig.bones, order);
   for (BoneData& bone : rig.bones)
   {
      bone.parent = (bone.parent < 0) ? -1 : newIndex[bone.parent];
   }
   for (SlotData& slot : rig.slots)
   {
      slot.bone = newIndex[slot.bone];
   }
   for (IkConstraintData& ik : rig.ikConstraints)
   {
      for (int& bone : ik.bones)
      {
         bone = newIndex[bone];
      }
      ik.target = newIndex[ik.target];
   }
   renumberPathBones(rig, newIndex);
   renumberTransformConstraintBones(rig, newIndex);
   renumberSliderBones(rig, newIndex);
   for (PhysicsConstraintData& physics : rig.physicsConstraints)
   {
      physics.bone = newIndex[physics.bone];
   }
   for (Animation& animation : project.spine.animations)
   {
      animation.bones = withNewKeys(animation.bones, newIndex);
   }
   for (SavedPose& saved : project.poses)
   {
      saved.pose.bones = reordered(saved.pose.bones, order);
   }
}

void reorderIkConstraints(Project& project, const std::vector<int>& order)
{
   Rig& rig = project.spine.rig;
   const std::vector<int> newIndex = newIndices(order, rig.ikConstraints.size());
   rig.ikConstraints = reordered(rig.ikConstraints, order);
   for (Animation& animation : project.spine.animations)
   {
      animation.ik = withNewKeys(animation.ik, newIndex);
   }
   for (SavedPose& saved : project.poses)
   {
      saved.pose.ik = reordered(saved.pose.ik, order);
   }
}

std::vector<int> allIndicesExcept(size_t count, const std::function<bool(int)>& isLeftOut)
{
   std::vector<int> order;
   for (int i = 0; i < static_cast<int>(count); ++i)
   {
      if (!isLeftOut(i))
      {
         order.push_back(i);
      }
   }
   return order;
}

// Parents before children, as Spine needs them, keeping the order otherwise.
void sortBonesParentsFirst(Project& project)
{
   const Rig& rig = project.spine.rig;
   std::vector<int> order;
   std::vector<bool> isPlaced(rig.bones.size(), false);
   std::function<void(int)> place = [&](int bone)
   {
      if (isPlaced[bone])
      {
         return;
      }
      isPlaced[bone] = true;
      if (rig.bones[bone].parent >= 0)
      {
         place(rig.bones[bone].parent);
      }
      order.push_back(bone);
   };
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      place(bone);
   }
   std::vector<int> unchanged(rig.bones.size());
   std::iota(unchanged.begin(), unchanged.end(), 0);
   if (order != unchanged)
   {
      reorderBones(project, order);
   }
}

bool isUsedBySlot(const Rig& rig, int bone)
{
   return std::ranges::any_of(rig.slots, [bone](const SlotData& s) { return s.bone == bone; });
}

bool hasChildren(const Rig& rig, int bone)
{
   return std::ranges::any_of(rig.bones, [bone](const BoneData& b) { return b.parent == bone; });
}

// Removes the constraints `shouldRemove` picks, and their targets when nothing else uses them.
void removeIkConstraints(Project& project, const std::function<bool(const IkConstraintData&)>& shouldRemove)
{
   Rig& rig = project.spine.rig;
   std::vector<std::string> targets;
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      if (shouldRemove(ik))
      {
         targets.push_back(rig.bones[ik.target].name);
      }
   }
   reorderIkConstraints(project, allIndicesExcept(rig.ikConstraints.size(), [&](int c) { return shouldRemove(rig.ikConstraints[c]); }));
   for (const std::string& name : targets)
   {
      const int target = rig.findBone(name);
      const bool isUnused = (target >= 0) && !rig.isIkTarget(target) && !isUsedBySlot(rig, target) && !hasChildren(rig, target);
      if (isUnused)
      {
         deleteBone(project, target);
      }
   }
}
}  // namespace

int rootBone(const Rig& rig)
{
   const auto it = std::ranges::find_if(rig.bones, [](const BoneData& b) { return b.parent < 0; });
   return (it == rig.bones.end()) ? -1 : static_cast<int>(it - rig.bones.begin());
}

std::string uniqueName(const std::string& base, const std::function<bool(const std::string&)>& isTaken)
{
   if (!isTaken(base))
   {
      return base;
   }
   for (int number = 2;; ++number)
   {
      const std::string candidate = base + "_" + std::to_string(number);
      if (!isTaken(candidate))
      {
         return candidate;
      }
   }
}

void appendBone(Project& project, const BoneData& bone)
{
   project.spine.rig.bones.push_back(bone);
   for (SavedPose& saved : project.poses)
   {
      saved.pose.bones.push_back(setupLocal(bone));
   }
}

WorldPose setupWorldWithoutIk(const Rig& rig)
{
   Rig withoutIk = rig;
   withoutIk.ikConstraints.clear();
   withoutIk.pathConstraints.clear();
   withoutIk.transformConstraints.clear();
   withoutIk.sliders.clear();
   return solveWorld(withoutIk, setupPose(withoutIk));
}

int ensureRootBone(Project& project)
{
   const int existing = rootBone(project.spine.rig);
   if (existing >= 0)
   {
      return existing;
   }
   BoneData root;
   root.name = rootBoneName;
   appendBone(project, root);
   return static_cast<int>(project.spine.rig.bones.size()) - 1;
}

int addPart(Project& project, const std::string& imageName, int width, int height, Vec2 centre)
{
   const int root = ensureRootBone(project);
   Rig& rig = project.spine.rig;
   const std::string name = uniquePartName(rig, imageName);
   const WorldPose world = setupWorldWithoutIk(rig);

   // Parts are drawn standing up: the bone of a tall part runs down it, like an arm hanging, and
   // the bone of a wide one up, like a head or a hip (pictureTip says the same).
   const bool isTall = height >= width;
   constexpr double downDegrees = -90.0;
   constexpr double upDegrees = 90.0;
   const Affine boneWorld = Affine::fromTransform(centre, isTall ? downDegrees : upDegrees, {1, 1});
   BoneData bone;
   bone.name = name;
   bone.parent = root;
   bone.length = height / 2.0;
   setBoneLocal(bone, world.bones[root].inverse() * boneWorld);
   appendBone(project, bone);

   RegionAttachment attachment;
   attachment.name = imageName;
   attachment.width = width;
   attachment.height = height;
   setAttachmentLocal(attachment, boneWorld.inverse() * Affine::translation(centre));

   SlotData slot;
   slot.name = name;
   slot.bone = static_cast<int>(rig.bones.size()) - 1;
   slot.setupAttachment = imageName;
   slot.attachments.push_back(attachment);
   return addSlot(project, slot);
}

int addBone(Project& project, int parent, Vec2 start, Vec2 end)
{
   Rig& rig = project.spine.rig;
   const WorldPose world = setupWorldWithoutIk(rig);
   const Affine parentTransform = world.bones[parent];
   const Affine boneWorld = worldAt(start, directionDegrees(end - start), parentTransform);
   BoneData bone;
   bone.name = uniqueName(defaultBoneName, [&rig](const std::string& name) { return rig.findBone(name) >= 0; });
   bone.parent = parent;
   bone.length = lengthOf(end - start) / std::max(decompose(boneWorld).scale.x, minimumBoneLength);
   setBoneLocal(bone, parentTransform.inverse() * boneWorld);
   appendBone(project, bone);
   return static_cast<int>(rig.bones.size()) - 1;
}

void moveBone(Rig& rig, int bone, Vec2 target)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   rig.bones[bone].position = parentWorld(rig, world, bone).inverse().apply(target);
}

void movePivot(Rig& rig, int bone, Vec2 pivot)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Affine& current = world.bones[bone];
   const double length = rig.bones[bone].length;
   const Vec2 oldTip = world.tip(bone, length);
   // A bone that still follows its picture keeps following it; one turned by hand keeps its tip.
   const std::optional<Vec2> oldPictureTip = pictureTip(rig, world, bone, world.origin(bone));
   const bool followsPicture = oldPictureTip && (lengthOf(*oldPictureTip - oldTip) < followsPictureDistance);
   const Vec2 tip = followsPicture ? pictureTip(rig, world, bone, pivot).value_or(oldTip) : oldTip;
   const double reach = lengthOf(tip - pivot);
   const bool keepsTip = (length > minimumBoneLength) && (reach > minimumBoneLength);
   const double degrees = keepsTip ? directionDegrees(tip - pivot) : decompose(current).rotation;
   const Affine moved = worldAt(pivot, degrees, current);
   setBoneWorld(rig, bone, moved);
   if (keepsTip)
   {
      rig.bones[bone].length = reach / std::max(decompose(moved).scale.x, minimumBoneLength);
   }
}

void aimBone(Rig& rig, int bone, Vec2 tip)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Vec2 origin = world.origin(bone);
   const double reach = lengthOf(tip - origin);
   if (reach <= minimumBoneLength)
   {
      return;
   }
   const Affine aimed = worldAt(origin, directionDegrees(tip - origin), world.bones[bone]);
   setBoneWorld(rig, bone, aimed);
   rig.bones[bone].length = reach / std::max(decompose(aimed).scale.x, minimumBoneLength);
}

bool setParent(Project& project, int bone, int parent)
{
   Rig& rig = project.spine.rig;
   if ((parent < 0) || rig.isDescendant(parent, bone))
   {
      return false;
   }
   if (rig.bones[bone].parent == parent)
   {
      return true;
   }
   const WorldPose world = setupWorldWithoutIk(rig);
   setBoneFromWorld(rig.bones[bone], world.bones[parent], world.bones[bone]);
   rig.bones[bone].parent = parent;
   sortBonesParentsFirst(project);
   return true;
}

bool hangOn(Project& project, int bone, int parent)
{
   Rig& rig = project.spine.rig;
   const Rig before = rig;
   const std::string name = rig.bones[bone].name;
   if (!setParent(project, bone, parent))
   {
      return false;
   }
   const int hung = rig.findBone(name);  // bones were sorted, so its index may have changed
   const int holder = rig.bones[hung].parent;
   if (rig.bones[holder].parent >= 0)
   {
      const WorldPose world = setupWorldWithoutIk(rig);
      if (const int next = continuingChild(rig, world, holder); next >= 0)
      {
         aimBone(rig, holder, world.origin(next));
      }
   }
   fitIkTargetsToChains(rig, before);
   return true;
}

void setSlotBone(Rig& rig, int slot, int bone)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Affine keepInPlace = world.bones[bone].inverse() * world.bones[rig.slots[slot].bone];
   for (RegionAttachment& attachment : rig.slots[slot].attachments)
   {
      setAttachmentLocal(attachment, keepInPlace * attachmentLocal(attachment));
   }
   rig.slots[slot].bone = bone;
}

bool renamePart(Rig& rig, int slot, const std::string& name)
{
   const int existing = rig.findSlot(name);
   if (name.empty() || ((existing >= 0) && (existing != slot)))
   {
      return false;
   }
   const std::string oldName = rig.slots[slot].name;
   rig.slots[slot].name = name;
   BoneData& bone = rig.bones[rig.slots[slot].bone];
   if ((bone.name == oldName) && (rig.findBone(name) < 0))
   {
      bone.name = name;
   }
   return true;
}

bool renameBone(Rig& rig, int bone, const std::string& name)
{
   const int existing = rig.findBone(name);
   if (name.empty() || ((existing >= 0) && (existing != bone)))
   {
      return false;
   }
   const std::string oldName = rig.bones[bone].name;
   rig.bones[bone].name = name;
   const int ownSlot = rig.findSlot(oldName);
   if ((ownSlot >= 0) && (rig.slots[ownSlot].bone == bone) && (rig.findSlot(name) < 0))
   {
      rig.slots[ownSlot].name = name;
   }
   return true;
}

void deletePart(Project& project, int slot)
{
   Rig& rig = project.spine.rig;
   const int bone = rig.slots[slot].bone;
   const bool isOwnBone = rig.bones[bone].name == rig.slots[slot].name;
   removeSlot(project, slot);
   if (isOwnBone && !isUsedBySlot(rig, bone))
   {
      deleteBone(project, bone);
   }
}

void deleteBone(Project& project, int bone)
{
   Rig& rig = project.spine.rig;
   if (rig.bones[bone].parent < 0)
   {
      return;
   }
   // Removing a constraint removes its target too, which can move this bone in the list.
   const std::string name = rig.bones[bone].name;
   unmarkLimbEnd(project, bone);
   const int unmarked = rig.findBone(name);
   removeIkConstraints(
      project,
      [unmarked](const IkConstraintData& ik)
      { return (ik.target == unmarked) || (std::ranges::find(ik.bones, unmarked) != ik.bones.end()); }
   );
   const int current = rig.findBone(name);
   removePhysicsConstraints(
      rig, project.spine.animations, [current](const PhysicsConstraintData& physics) { return physics.bone == current; }
   );
   const int parent = rig.bones[current].parent;
   for (int child = 0; child < static_cast<int>(rig.bones.size()); ++child)
   {
      if (rig.bones[child].parent == current)
      {
         setParent(project, child, parent);
      }
   }
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      if (rig.slots[slot].bone == current)
      {
         setSlotBone(rig, slot, parent);
      }
   }
   detachPathsFromBone(project, current, parent);
   detachTransformConstraintsFromBone(project, current);
   detachSlidersFromBone(project, current);
   reorderBones(project, allIndicesExcept(rig.bones.size(), [current](int b) { return b == current; }));
}

void moveInDrawOrder(Project& project, int slot, int index)
{
   const int count = static_cast<int>(project.spine.rig.slots.size());
   std::vector<int> order = allIndicesExcept(count, [slot](int s) { return s == slot; });
   order.insert(order.begin() + std::clamp(index, 0, count - 1), slot);
   reorderSlots(project, order);
}

int limbEndConstraint(const Rig& rig, int bone)
{
   const int parent = rig.bones[bone].parent;
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      const IkConstraintData& ik = rig.ikConstraints[i];
      if (ik.hasBend() && (ik.bones[1] == parent))
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

bool canBeLimbEnd(const Rig& rig, int bone)
{
   const int lower = rig.bones[bone].parent;
   const int upper = (lower < 0) ? -1 : rig.bones[lower].parent;
   return (upper >= 0) && (rig.bones[upper].parent >= 0);
}

int markLimbEnd(Project& project, int bone)
{
   Rig& rig = project.spine.rig;
   const int existing = limbEndConstraint(rig, bone);
   if (existing >= 0)
   {
      return existing;
   }
   if (!canBeLimbEnd(rig, bone))
   {
      return -1;
   }
   const int lower = rig.bones[bone].parent;
   const int upper = rig.bones[lower].parent;
   // The IK moves the end of the lower bone onto the target, so the bones must point at the
   // next joint for the hand to stay on its wrist.
   aimBone(rig, upper, setupWorldWithoutIk(rig).origin(lower));
   aimBone(rig, lower, setupWorldWithoutIk(rig).origin(bone));

   const int root = rootBone(rig);
   const WorldPose world = setupWorldWithoutIk(rig);
   const std::string name = rig.bones[bone].name;
   BoneData target;
   target.name = uniqueName(name + limbTargetSuffix, [&rig](const std::string& n) { return rig.findBone(n) >= 0; });
   target.parent = root;
   target.position = world.bones[root].inverse().apply(world.origin(bone));
   target.color = limbTargetColor;
   appendBone(project, target);

   IkConstraintData ik;
   ik.name = uniqueName(name + limbConstraintSuffix, [&rig](const std::string& n) { return rig.findIkConstraint(n) >= 0; });
   ik.bones = {upper, lower};
   ik.target = static_cast<int>(rig.bones.size()) - 1;
   rig.ikConstraints.push_back(ik);
   for (SavedPose& saved : project.poses)
   {
      saved.pose.ik.push_back(ik.setup);
   }
   fitIkTargetsToChains(rig);
   return static_cast<int>(rig.ikConstraints.size()) - 1;
}

void unmarkLimbEnd(Project& project, int bone)
{
   const int constraint = limbEndConstraint(project.spine.rig, bone);
   if (constraint < 0)
   {
      return;
   }
   const std::string name = project.spine.rig.ikConstraints[constraint].name;
   removeIkConstraints(project, [&name](const IkConstraintData& ik) { return ik.name == name; });
}

namespace
{
// On which side of the line from hip to foot the knee is drawn: positive on the left.
double bendSide(const Rig& rig, const IkConstraintData& ik)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Vec2 hip = world.origin(ik.bones[0]);
   const Vec2 reach = world.tip(ik.bones[1], rig.bones[ik.bones[1]].length) - hip;
   const Vec2 toJoint = world.origin(ik.bones[1]) - hip;
   return (reach.x * toJoint.y) - (reach.y * toJoint.x);
}
}  // namespace

void fitIkTargetsToChains(Rig& rig, const Rig& before)
{
   const Rig changed = rig;
   fitIkTargetsToChains(rig);
   for (IkConstraintData& ik : rig.ikConstraints)
   {
      const auto old = std::ranges::find(before.ikConstraints, ik.name, &IkConstraintData::name);
      if ((old == before.ikConstraints.end()) || !old->hasBend() || !ik.hasBend())
      {
         continue;
      }
      if (bendSide(before, *old) * bendSide(changed, ik) > 0)
      {
         ik.setup.bendPositive = old->setup.bendPositive;
      }
   }
}

void fitIkTargetsToChains(Rig& rig)
{
   for (IkConstraintData& ik : rig.ikConstraints)
   {
      const WorldPose world = setupWorldWithoutIk(rig);
      const int last = ik.bones.back();
      const Vec2 tip = world.tip(last, rig.bones[last].length);
      if (ik.hasBend())
      {
         // A positive bend puts the joint on the right of the line from the root to the target.
         const double side = bendSide(rig, ik);
         if (std::abs(side) > straightLimbTolerance)
         {
            ik.setup.bendPositive = side < 0;
         }
      }
      if (!rig.isDescendant(ik.target, last))
      {
         moveBone(rig, ik.target, tip);
      }
   }
}
