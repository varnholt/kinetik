#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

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
   // Samples per pixel along each axis. 1 samples each pixel's centre, as the pixel art path
   // wants it; more give smooth, anti-aliased edges and clean shrinking.
   int samplesPerAxis = 1;
   // Splits the canvas into bands drawn side by side on every core. Off where the caller already
   // draws several canvases side by side, so the threads stay near the number of cores.
   bool isSplitIntoBands = true;
};

// What a slot does to the pixels of its part: its colour and how they are laid on.
struct PartLook
{
   Color color;
   BlendMode blend = BlendMode::Normal;
   std::optional<Color> dark;  // tint black
};

// A visible part as it is laid on the canvas. The image and the mesh belong to the project.
struct DrawnPart
{
   int slot = 0;
   std::string imageName;
   const Image* image = nullptr;
   Affine imageToCanvas;  // image pixels (y down) to canvas pixels, for a part without a mesh
   PartLook look;
   const Mesh* mesh = nullptr;    // null for a plain picture
   std::vector<Vec2> meshPoints;  // where the mesh's points are on the canvas
   std::vector<Vec2> clip;        // the outline of the mask on it, on the canvas; empty for none
};

// Every visible part of `pose`, back to front: what renderPose draws, and what a player elsewhere
// has to draw to show the same picture.
std::vector<DrawnPart>
drawnParts(const Rig& rig, const Pose& pose, const WorldPose& world, const ImageLookup& images, const RenderOptions& options);

// Draws all visible attachments of `pose`, as the options' skin shows them, in its draw order,
// tinted by the slot colours and laid on as their blend modes say, with bilinear filtering.
// Meshes are drawn as their triangles, with the points where their bones and deform keys put them.
void renderPose(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   const ImageLookup& images,
   const RenderOptions& options,
   Image& canvas
);

// An area of the canvas, in canvas pixels.
struct CanvasBounds
{
   double minX = 0;
   double minY = 0;
   double maxX = 0;
   double maxY = 0;
};

// The area covering both.
CanvasBounds united(const CanvasBounds& l, const CanvasBounds& r);

// The canvas area covered by the visible attachments of `pose`, as `renderPose` would draw them,
// or nothing when nothing is drawn.
std::optional<CanvasBounds>
drawnBounds(const Rig& rig, const Pose& pose, const WorldPose& world, const ImageLookup& images, const RenderOptions& options);

// Canvas transform of an attachment image: image pixels (y down) to canvas pixels.
Affine attachmentToCanvas(const RegionAttachment& attachment, const Image& image, const Affine& boneWorld, const Affine& view);
