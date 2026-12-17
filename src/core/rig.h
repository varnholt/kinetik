#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/affine.h"

// Setup data of a 2D cutout rig, following the Spine skeleton model: bones in a hierarchy,
// slots in draw order (back to front), region attachments from the default skin, and IK
// constraints. Units are pixels of the large art; y points up; rotations are degrees,
// counter-clockwise.

// How a bone takes its parent's transform (Spine's "transform" field).
enum class TransformMode
{
   Normal,
   NoScale  // follows the parent's position and rotation but not its scale, e.g. a boot under a squashed shin
};

struct BoneData
{
   std::string name;
   int parent = -1;
   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
   double length = 0;
   std::string color;
   TransformMode transform = TransformMode::Normal;
};

struct RegionAttachment
{
   std::string name;
   std::string path;  // image name without extension; empty means `name`
   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
   double width = 0;
   double height = 0;

   const std::string& imageName() const
   {
      return path.empty() ? name : path;
   }
};

struct SlotData
{
   std::string name;
   int bone = 0;
   std::optional<std::string> setupAttachment;
   std::vector<RegionAttachment> attachments;
};

struct IkConstraintData
{
   std::string name;
   std::vector<int> bones;  // one or two bones, parent first
   int target = 0;
   bool bendPositive = true;
   double mix = 1;
};

struct Rig
{
   std::vector<BoneData> bones;  // parents always come before their children
   std::vector<SlotData> slots;  // draw order, back to front
   std::vector<IkConstraintData> ikConstraints;

   int findBone(const std::string& name) const;
   int findSlot(const std::string& name) const;
   int findIkConstraint(const std::string& name) const;
   const RegionAttachment* findAttachment(int slot, const std::string& name) const;

   // True if `bone` is `ancestor` or lies below it.
   bool isDescendant(int bone, int ancestor) const;

   // Bones whose position is driven by IK (the target is what the user drags instead).
   bool isIkTarget(int bone) const;

   // The IK constraint whose chain holds `bone`, or -1.
   int ikConstraintContaining(int bone) const;
};
