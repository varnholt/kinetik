#include "core/rig.h"

#include <algorithm>
#include <array>
#include <utility>

namespace
{
auto isSkinEntry(int slot, const std::string& name)
{
   return [slot, name](const SkinAttachment& entry) { return (entry.slot == slot) && (entry.attachment.name == name); };
}

constexpr std::array<std::pair<WidthMode, const char*>, 3> widthModeNames{{
   {WidthMode::Keep, "none"},
   {WidthMode::Uniform, "uniform"},
   {WidthMode::Volume, "volume"},
}};

constexpr std::array<std::pair<BoneProperty, const char*>, 6> bonePropertyNames{{
   {BoneProperty::Rotate, "rotate"},
   {BoneProperty::X, "x"},
   {BoneProperty::Y, "y"},
   {BoneProperty::ScaleX, "scaleX"},
   {BoneProperty::ScaleY, "scaleY"},
   {BoneProperty::ShearY, "shearY"},
}};
}  // namespace

const char* widthModeName(WidthMode mode)
{
   return widthModeNames[static_cast<size_t>(mode)].second;
}

WidthMode widthModeNamed(const std::string& name)
{
   const auto known = std::ranges::find_if(widthModeNames, [&name](const auto& entry) { return name == entry.second; });
   return (known != widthModeNames.end()) ? known->first : WidthMode::Keep;
}

const char* bonePropertyName(BoneProperty property)
{
   return bonePropertyNames[static_cast<size_t>(property)].second;
}

std::optional<BoneProperty> bonePropertyNamed(const std::string& name)
{
   const auto known = std::ranges::find_if(bonePropertyNames, [&name](const auto& entry) { return name == entry.second; });
   return (known != bonePropertyNames.end()) ? std::optional(known->first) : std::nullopt;
}

const RegionAttachment* Skin::find(int slot, const std::string& attachmentName) const
{
   const auto it = std::ranges::find_if(attachments, isSkinEntry(slot, attachmentName));
   return (it == attachments.end()) ? nullptr : &it->attachment;
}

const PathAttachment* Skin::findPath(int slot, const std::string& pathName) const
{
   const auto it =
      std::ranges::find_if(paths, [&](const SkinPath& entry) { return (entry.slot == slot) && (entry.path.name == pathName); });
   return (it == paths.end()) ? nullptr : &it->path;
}

void Skin::set(int slot, const RegionAttachment& attachment)
{
   const auto it = std::ranges::find_if(attachments, isSkinEntry(slot, attachment.name));
   if (it != attachments.end())
   {
      it->attachment = attachment;
      return;
   }
   attachments.push_back({slot, attachment});
}

void Skin::remove(int slot, const std::string& attachmentName)
{
   std::erase_if(attachments, isSkinEntry(slot, attachmentName));
}

int Rig::findBone(const std::string& name) const
{
   const auto it = std::ranges::find(bones, name, &BoneData::name);
   return (it == bones.end()) ? -1 : static_cast<int>(it - bones.begin());
}

int Rig::findSlot(const std::string& name) const
{
   const auto it = std::ranges::find(slots, name, &SlotData::name);
   return (it == slots.end()) ? -1 : static_cast<int>(it - slots.begin());
}

int Rig::findIkConstraint(const std::string& name) const
{
   const auto it = std::ranges::find(ikConstraints, name, &IkConstraintData::name);
   return (it == ikConstraints.end()) ? -1 : static_cast<int>(it - ikConstraints.begin());
}

int Rig::findPathConstraint(const std::string& name) const
{
   const auto it = std::ranges::find(pathConstraints, name, &PathConstraintData::name);
   return (it == pathConstraints.end()) ? -1 : static_cast<int>(it - pathConstraints.begin());
}

int Rig::findTransformConstraint(const std::string& name) const
{
   const auto it = std::ranges::find(transformConstraints, name, &TransformConstraintData::name);
   return (it == transformConstraints.end()) ? -1 : static_cast<int>(it - transformConstraints.begin());
}

int Rig::findEvent(const std::string& name) const
{
   const auto it = std::ranges::find(events, name, &EventData::name);
   return (it == events.end()) ? -1 : static_cast<int>(it - events.begin());
}

int Rig::findSlider(const std::string& name) const
{
   const auto it = std::ranges::find(sliders, name, &SliderConstraintData::name);
   return (it == sliders.end()) ? -1 : static_cast<int>(it - sliders.begin());
}

int Rig::findPhysicsConstraint(const std::string& name) const
{
   const auto it = std::ranges::find(physicsConstraints, name, &PhysicsConstraintData::name);
   return (it == physicsConstraints.end()) ? -1 : static_cast<int>(it - physicsConstraints.begin());
}

int Rig::physicsConstraintOn(int bone) const
{
   const auto it = std::ranges::find(physicsConstraints, bone, &PhysicsConstraintData::bone);
   return (it == physicsConstraints.end()) ? -1 : static_cast<int>(it - physicsConstraints.begin());
}

const ClippingAttachment* Rig::findClipping(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& clippings = slots[slot].clippings;
   const auto it = std::ranges::find(clippings, name, &ClippingAttachment::name);
   return (it == clippings.end()) ? nullptr : &*it;
}

const BoundingBoxAttachment* Rig::findBoundingBox(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& boxes = slots[slot].boundingBoxes;
   const auto it = std::ranges::find(boxes, name, &BoundingBoxAttachment::name);
   return (it == boxes.end()) ? nullptr : &*it;
}

const RegionAttachment* Rig::findAttachment(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& attachments = slots[slot].attachments;
   const auto it = std::ranges::find(attachments, name, &RegionAttachment::name);
   return (it == attachments.end()) ? nullptr : &*it;
}

const PathAttachment* Rig::findPath(int slot, const std::string& name) const
{
   if ((slot < 0) || (slot >= static_cast<int>(slots.size())))
   {
      return nullptr;
   }
   const auto& paths = slots[slot].paths;
   const auto it = std::ranges::find(paths, name, &PathAttachment::name);
   return (it == paths.end()) ? nullptr : &*it;
}

const PathAttachment* Rig::resolvePath(int slot, const std::string& name, int skin) const
{
   if ((skin >= 0) && (skin < static_cast<int>(skins.size())))
   {
      if (const PathAttachment* own = skins[skin].findPath(slot, name))
      {
         return own;
      }
   }
   return findPath(slot, name);
}

std::optional<int> Rig::findSkin(const std::string& name) const
{
   if (name == defaultSkinName)
   {
      return defaultSkin;
   }
   const auto it = std::ranges::find(skins, name, &Skin::name);
   if (it == skins.end())
   {
      return std::nullopt;
   }
   return static_cast<int>(it - skins.begin());
}

const std::string& Rig::skinName(int skin) const
{
   static const std::string defaultName = defaultSkinName;
   return ((skin >= 0) && (skin < static_cast<int>(skins.size()))) ? skins[skin].name : defaultName;
}

const RegionAttachment* Rig::resolveAttachment(int slot, const std::string& name, int skin) const
{
   if ((skin >= 0) && (skin < static_cast<int>(skins.size())))
   {
      if (const RegionAttachment* own = skins[skin].find(slot, name))
      {
         return own;
      }
   }
   return findAttachment(slot, name);
}

std::vector<std::string> Rig::attachmentNames(int slot) const
{
   std::vector<std::string> names;
   auto add = [&names](const std::string& name)
   {
      if (std::ranges::find(names, name) == names.end())
      {
         names.push_back(name);
      }
   };
   for (const RegionAttachment& attachment : slots[slot].attachments)
   {
      add(attachment.name);
   }
   for (const ClippingAttachment& clipping : slots[slot].clippings)
   {
      add(clipping.name);
   }
   for (const Skin& skin : skins)
   {
      for (const SkinAttachment& entry : skin.attachments)
      {
         if (entry.slot == slot)
         {
            add(entry.attachment.name);
         }
      }
   }
   return names;
}

std::vector<std::string> Rig::imageNames() const
{
   std::vector<std::string> names;
   auto add = [&names](const RegionAttachment& attachment)
   {
      const int count = attachment.sequence ? attachment.sequence->count : 1;
      for (int index = 0; index < count; ++index)
      {
         std::string name = attachment.imageNameAt(index);
         if (std::ranges::find(names, name) == names.end())
         {
            names.push_back(std::move(name));
         }
      }
   };
   for (const SlotData& slot : slots)
   {
      std::ranges::for_each(slot.attachments, add);
   }
   for (const Skin& skin : skins)
   {
      for (const SkinAttachment& entry : skin.attachments)
      {
         add(entry.attachment);
      }
   }
   return names;
}

bool Rig::isDescendant(int bone, int ancestor) const
{
   for (int b = bone; b >= 0; b = bones[b].parent)
   {
      if (b == ancestor)
      {
         return true;
      }
   }
   return false;
}

bool Rig::isIkTarget(int bone) const
{
   return std::ranges::any_of(ikConstraints, [bone](const IkConstraintData& ik) { return ik.target == bone; });
}

int Rig::ikConstraintContaining(int bone) const
{
   for (size_t i = 0; i < ikConstraints.size(); ++i)
   {
      if (std::ranges::find(ikConstraints[i].bones, bone) != ikConstraints[i].bones.end())
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int Rig::ikConstraintFor(int bone) const
{
   const auto targeting = std::ranges::find(ikConstraints, bone, &IkConstraintData::target);
   if (targeting != ikConstraints.end())
   {
      return static_cast<int>(targeting - ikConstraints.begin());
   }
   return ikConstraintContaining(bone);
}

int Rig::pathConstraintContaining(int bone) const
{
   for (size_t i = 0; i < pathConstraints.size(); ++i)
   {
      if (std::ranges::find(pathConstraints[i].bones, bone) != pathConstraints[i].bones.end())
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

int Rig::transformConstraintContaining(int bone) const
{
   const auto it = std::ranges::find_if(
      transformConstraints, [bone](const TransformConstraintData& c) { return std::ranges::find(c.bones, bone) != c.bones.end(); }
   );
   return (it == transformConstraints.end()) ? -1 : static_cast<int>(it - transformConstraints.begin());
}

std::vector<ConstraintStep> Rig::constraintSolveOrder() const
{
   struct Ordered
   {
      int order = 0;
      ConstraintStep step;
   };
   std::vector<Ordered> all;
   for (size_t i = 0; i < ikConstraints.size(); ++i)
   {
      all.push_back({ikConstraints[i].order, {ConstraintStep::Kind::Ik, static_cast<int>(i)}});
   }
   for (size_t i = 0; i < transformConstraints.size(); ++i)
   {
      all.push_back({transformConstraints[i].order, {ConstraintStep::Kind::Transform, static_cast<int>(i)}});
   }
   for (size_t i = 0; i < pathConstraints.size(); ++i)
   {
      all.push_back({pathConstraints[i].order, {ConstraintStep::Kind::Path, static_cast<int>(i)}});
   }
   for (size_t i = 0; i < physicsConstraints.size(); ++i)
   {
      all.push_back({physicsConstraints[i].order, {ConstraintStep::Kind::Physics, static_cast<int>(i)}});
   }
   for (size_t i = 0; i < sliders.size(); ++i)
   {
      all.push_back({sliders[i].order, {ConstraintStep::Kind::Slider, static_cast<int>(i)}});
   }
   std::ranges::stable_sort(all, {}, &Ordered::order);
   std::vector<ConstraintStep> steps;
   for (const Ordered& entry : all)
   {
      steps.push_back(entry.step);
   }
   return steps;
}

int Rig::nextConstraintOrder() const
{
   int next = 0;
   for (const IkConstraintData& ik : ikConstraints)
   {
      next = std::max(next, ik.order + 1);
   }
   for (const PathConstraintData& path : pathConstraints)
   {
      next = std::max(next, path.order + 1);
   }
   for (const TransformConstraintData& transform : transformConstraints)
   {
      next = std::max(next, transform.order + 1);
   }
   for (const PhysicsConstraintData& physics : physicsConstraints)
   {
      next = std::max(next, physics.order + 1);
   }
   for (const SliderConstraintData& slider : sliders)
   {
      next = std::max(next, slider.order + 1);
   }
   return next;
}
