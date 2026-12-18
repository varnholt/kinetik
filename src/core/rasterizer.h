#pragma once

#include <functional>
#include <string>

#include "core/affine.h"
#include "core/image.h"
#include "core/pose.h"
#include "core/rig.h"

// Looks up the image of a region attachment by its image name.
using ImageLookup = std::function<const Image*(const std::string& imageName)>;

struct RenderOptions
{
   Affine view;          // rig space (y up) to canvas pixels (y down)
   int hiddenSlot = -1;  // e.g. the grid marker, which only marks the pixel grid
   int skin = defaultSkin;
};

// Draws all visible attachments of `pose`, as the options' skin shows them, in its draw order,
// tinted by the slot colours, with bilinear filtering. Meshes are drawn as their triangles, with
// the points where their bones and deform keys put them.
void renderPose(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   const ImageLookup& images,
   const RenderOptions& options,
   Image& canvas
);

// Canvas transform of an attachment image: image pixels (y down) to canvas pixels.
Affine attachmentToCanvas(const RegionAttachment& attachment, const Image& image, const Affine& boneWorld, const Affine& view);
