#include "core/layer_import.h"

#include <cmath>

#include "core/pose.h"

namespace
{
constexpr const char* rootBoneName = "root";
constexpr double pointingDown = -90.0;
constexpr double pointingUp = 90.0;

Vec2 centreOf(const DrawnLayer& layer)
{
   return {layer.left + layer.image.width / 2.0, layer.top + layer.image.height / 2.0};
}

Vec2 centreOf(const LayerBox& box)
{
   return {box.left + box.width / 2.0, box.top + box.height / 2.0};
}

LayerBox boxOf(const DrawnLayer& layer)
{
   return {layer.left, layer.top, layer.image.width, layer.image.height};
}

// Canvas pixels (y down) to rig space (y up, root at 0).
Vec2 toRig(Vec2 canvas, Vec2 rootOnCanvas)
{
   return {canvas.x - rootOnCanvas.x, rootOnCanvas.y - canvas.y};
}

// The slot whose attachment shows the image, or -1.
int slotShowing(const Rig& rig, const std::string& imageName)
{
   for (size_t s = 0; s < rig.slots.size(); ++s)
   {
      for (const RegionAttachment& attachment : rig.slots[s].attachments)
      {
         if (attachment.imageName() == imageName)
         {
            return static_cast<int>(s);
         }
      }
   }
   return -1;
}

template <typename Find>
std::string unusedName(const std::string& wanted, Find&& isTaken)
{
   std::string name = wanted;
   for (int number = 2; isTaken(name); ++number)
   {
      name = wanted + "_" + std::to_string(number);
   }
   return name;
}

// A first guess the artist corrects while rigging: parts taller than wide are limbs and hang
// from the middle of their top edge; all others turn around their centre.
BoneData guessBone(const DrawnLayer& layer, Vec2 rootOnCanvas)
{
   BoneData bone;
   bone.parent = 0;
   const bool isLimb = layer.image.height > layer.image.width;
   if (isLimb)
   {
      bone.position = toRig({layer.left + layer.image.width / 2.0, static_cast<double>(layer.top)}, rootOnCanvas);
      bone.rotation = pointingDown;
      bone.length = layer.image.height;
   }
   else
   {
      bone.position = toRig(centreOf(layer), rootOnCanvas);
      bone.rotation = pointingUp;
      bone.length = layer.image.height / 2.0;
   }
   return bone;
}

void addBone(Project& project, BoneData bone)
{
   for (SavedPose& saved : project.poses)
   {
      saved.pose.bones.push_back({bone.position, bone.rotation, bone.scale});
   }
   project.spine.rig.bones.push_back(std::move(bone));
}

// Skins, animations and saved poses refer to slots by index, so they make room for the new one.
void insertSlot(Project& project, int index, SlotData slot)
{
   for (Skin& skin : project.spine.rig.skins)
   {
      for (SkinAttachment& entry : skin.attachments)
      {
         entry.slot += (entry.slot >= index) ? 1 : 0;
      }
   }
   for (Animation& animation : project.spine.animations)
   {
      std::map<int, Keys<AttachmentName>> shifted;
      for (auto& [s, keys] : animation.attachments)
      {
         shifted[(s >= index) ? s + 1 : s] = std::move(keys);
      }
      animation.attachments = std::move(shifted);
   }
   for (SavedPose& saved : project.poses)
   {
      saved.pose.attachments.insert(saved.pose.attachments.begin() + index, slot.setupAttachment);
   }
   project.spine.rig.slots.insert(project.spine.rig.slots.begin() + index, std::move(slot));
}

// Just above the part drawn below it, or else just below the part drawn above it, so a layer
// added to the drawing lands at the same depth in the rig.
int drawOrderIndex(const Rig& rig, const LayeredImage& drawing, size_t layer)
{
   for (size_t below = layer; below-- > 0;)
   {
      if (const int slot = slotShowing(rig, drawing.layers[below].name); slot >= 0)
      {
         return slot + 1;
      }
   }
   for (size_t above = layer + 1; above < drawing.layers.size(); ++above)
   {
      if (const int slot = slotShowing(rig, drawing.layers[above].name); slot >= 0)
      {
         return slot;
      }
   }
   return static_cast<int>(rig.slots.size());
}

void addPart(Project& project, const LayeredImage& drawing, size_t layerIndex)
{
   Rig& rig = project.spine.rig;
   const DrawnLayer& layer = drawing.layers[layerIndex];
   BoneData bone = guessBone(layer, project.settings.layerSource.rootOnCanvas);
   bone.name = unusedName(layer.name, [&rig](const std::string& n) { return rig.findBone(n) >= 0; });

   // The image stays where it was drawn: its centre, seen from the bone.
   RegionAttachment attachment;
   attachment.name = layer.name;
   const Affine boneToRig = Affine::fromTransform(bone.position, bone.rotation, {1, 1});
   attachment.position = boneToRig.inverse().apply(toRig(centreOf(layer), project.settings.layerSource.rootOnCanvas));
   attachment.rotation = -bone.rotation;
   attachment.width = layer.image.width;
   attachment.height = layer.image.height;

   SlotData slot;
   slot.name = unusedName(layer.name, [&rig](const std::string& n) { return rig.findSlot(n) >= 0; });
   slot.bone = static_cast<int>(rig.bones.size());
   slot.setupAttachment = attachment.name;
   slot.attachments.push_back(attachment);

   const int index = drawOrderIndex(rig, drawing, layerIndex);
   addBone(project, std::move(bone));
   insertSlot(project, index, std::move(slot));
}

// The part moves as far as its layer moved in the drawing (a sleeve drawn longer grows at the
// cuff, not at both ends). Without an earlier position its centre stays.
void updatePart(Project& project, int slot, const DrawnLayer& layer)
{
   Rig& rig = project.spine.rig;
   Vec2 shift;
   const auto earlier = project.settings.layerSource.parts.find(layer.name);
   if (earlier != project.settings.layerSource.parts.end())
   {
      const Vec2 moved = centreOf(layer) - centreOf(earlier->second);
      const WorldPose world = solveWorld(rig, setupPose(rig));
      shift = world.bones[rig.slots[slot].bone].inverse().applyToDirection({moved.x, -moved.y});
   }
   for (RegionAttachment& attachment : rig.slots[slot].attachments)
   {
      if (attachment.imageName() == layer.name)
      {
         attachment.position = attachment.position + shift;
         attachment.width = layer.image.width;
         attachment.height = layer.image.height;
      }
   }
}

bool isUnchanged(const Project& project, const DrawnLayer& layer)
{
   const Image* current = project.image(layer.name);
   const auto earlier = project.settings.layerSource.parts.find(layer.name);
   const bool isSamePlace = (earlier != project.settings.layerSource.parts.end()) && (earlier->second == boxOf(layer));
   return isSamePlace && (current != nullptr) && (current->width == layer.image.width) && (current->pixels == layer.image.pixels);
}

// A fresh project gets a root at the bottom middle of the canvas, where a character stands,
// and a sprite cell that holds the whole canvas.
void setUpEmptyProject(Project& project, const LayeredImage& drawing)
{
   project.spine.rig.bones.push_back({.name = rootBoneName});
   for (SavedPose& saved : project.poses)
   {
      saved.pose.bones.push_back({});
   }
   PixelSettings& pixel = project.settings.pixel;
   if (drawing.isPixelArt)
   {
      pixel.scale = 1;
      pixel.shrink.scale = 1;
   }
   pixel.cell.width = static_cast<int>(std::ceil(static_cast<double>(drawing.width) / pixel.scale));
   pixel.cell.height = static_cast<int>(std::ceil(static_cast<double>(drawing.height) / pixel.scale));
   pixel.cell.origin = {pixel.cell.width / 2.0, static_cast<double>(pixel.cell.height)};
}
}  // namespace

LayerImportSummary importLayers(Project& project, const LayeredImage& drawing, const std::string& sourceFile)
{
   LayerSource& source = project.settings.layerSource;
   if (project.spine.rig.bones.empty())
   {
      setUpEmptyProject(project, drawing);
   }
   if (source.parts.empty())
   {
      source.rootOnCanvas = {drawing.width / 2.0, static_cast<double>(drawing.height)};
   }

   LayerImportSummary summary;
   for (size_t i = 0; i < drawing.layers.size(); ++i)
   {
      const DrawnLayer& layer = drawing.layers[i];
      const int slot = slotShowing(project.spine.rig, layer.name);
      if ((slot >= 0) && isUnchanged(project, layer))
      {
         continue;
      }
      if (slot >= 0)
      {
         updatePart(project, slot, layer);
         ++summary.updated;
      }
      else
      {
         addPart(project, drawing, i);
         ++summary.added;
      }
      project.setImage(layer.name, layer.image);
      source.parts[layer.name] = boxOf(layer);
   }
   source.file = sourceFile;
   project.loadPalette();
   return summary;
}
