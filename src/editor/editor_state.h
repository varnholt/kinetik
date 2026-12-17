#pragma once

#include "core/image.h"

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
   bool showReferenceGhost = false;
   float referenceOpacity = 0.4f;
   OnionSkin onion;
   float playbackSpeed = 1.0f;
   bool repeatPlayback = true;  // play once-only animations over and over in the editor
};

enum class PoseTool
{
   Pose,  // rotate bones, drag IK targets, move the root
   Move,  // translate any bone
   Chain  // drag a bone tip and bend the bones above it
};
