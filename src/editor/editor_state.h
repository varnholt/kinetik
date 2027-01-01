#pragma once

#include <vector>

#include "core/image.h"
#include "core/mesh_generation.h"
#include "core/mesh_weights.h"

struct OnionSkin
{
   bool enabled = false;
   int before = 1;
   int after = 1;
   float opacity = 0.3f;
};

// Display options shared by the panels.
struct ViewOptions
{
   bool showBones = true;
   bool showPixelGrid = false;
   bool showCell = true;
   bool showMotionPath = false;
   bool showHitboxes = true;
   bool showMasks = true;  // the outlines; masks always cut
   bool showReferenceGhost = false;
   float referenceOpacity = 0.4f;
   OnionSkin onion;
   float playbackSpeed = 1.0f;
   bool repeatPlayback = true;  // play once-only animations over and over in the editor
};

// What a drag on the stage does in Rig mode.
enum class RigTool
{
   Arrange,     // move parts and their pivots, drop a loose part onto the one it belongs to
   Bones,       // draw bones
   Path,        // draw paths for tails and ropes to follow
   MeshPoints,  // move, add and remove the points of the picked part's mesh
   Weights      // paint how strongly the picked part's mesh points follow a bone
};

// The settings of Rig mode's mesh tools.
struct MeshSettings
{
   float detail = static_cast<float>(defaultMeshDetail);  // 0: few big triangles, 1: many small ones
   WeightBrush brush = WeightBrush::More;
   int brushBone = -1;               // the bone the weight brush paints; -1: the picked part's own
   float brushRadius = 40.0f;        // screen pixels
   float brushStrength = 0.3f;       // per dab, 0 to 1
   bool isPickingBone = false;       // the next click on the stage picks the brush's bone
   std::vector<int> selectedPoints;  // the mesh tool's chosen points, whose weights can be typed
   int selectedPointsPart = -1;      // the part those points belong to
};

enum class PoseTool
{
   Pose,   // rotate bones, drag IK targets, move the root
   Move,   // translate any bone
   Chain,  // drag a bone tip and bend the bones above it
   Push    // drag the points of bending parts and paths on this frame
};
