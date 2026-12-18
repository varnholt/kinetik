#include "core/skins.h"

std::string uniqueSkinName(const Rig& rig, const std::string& base)
{
   std::string name = base;
   for (int number = 2; rig.findSkin(name).has_value(); ++number)
   {
      name = base + " " + std::to_string(number);
   }
   return name;
}

const RegionAttachment* findAttachmentInAnySkin(const Rig& rig, int slot, const std::string& name)
{
   if (const RegionAttachment* attachment = rig.findAttachment(slot, name))
   {
      return attachment;
   }
   for (const Skin& skin : rig.skins)
   {
      if (const RegionAttachment* attachment = skin.find(slot, name))
      {
         return attachment;
      }
   }
   return nullptr;
}

RegionAttachment swappedPart(const RegionAttachment& base, const Image* baseImage, const std::string& imageName, const Image* image)
{
   RegionAttachment part = base;
   part.path = (imageName == base.name) ? std::string() : imageName;
   if (part.mesh && !part.link)
   {
      // The new picture bends exactly like the one it replaces: it shares that mesh.
      part.link = MeshLink{defaultSkinName, base.name, true};
   }
   const bool canScale = (baseImage != nullptr) && (image != nullptr) && !baseImage->isEmpty() && !image->isEmpty();
   if (canScale)
   {
      part.width = base.width * image->width / baseImage->width;
      part.height = base.height * image->height / baseImage->height;
   }
   return part;
}
