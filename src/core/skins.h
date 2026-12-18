#pragma once

#include <string>

#include "core/image.h"
#include "core/rig.h"

// Helpers for editing skins: names for new skins, and the parts that swap one image for another.

// `base` if no skin is called that, else `base 2`, `base 3`, ...: the first free name.
std::string uniqueSkinName(const Rig& rig, const std::string& base);

// The attachment `name` of `slot` from the default skin, else from the first skin that has it.
const RegionAttachment* findAttachmentInAnySkin(const Rig& rig, int slot, const std::string& name);

// The part a skin shows in place of `base`: the same name and placement, with `imageName` as
// its image. Its size follows the new image, at the scale `base` draws its own image. A mesh
// part's picture shares the mesh of the default skin's `base`.
RegionAttachment swappedPart(const RegionAttachment& base, const Image* baseImage, const std::string& imageName, const Image* image);
