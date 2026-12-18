#pragma once

#include <string>

#include <imgui.h>

#include "core/affine.h"
#include "core/rig.h"

// Helpers for dialogs that show a character (or a video) in a pane and let bones be picked on it.

// Where a pane shows its picture on screen: corner and scale from picture pixels.
struct PaneView
{
   ImVec2 corner;
   float scale = 1;
   Vec2 shownFrom;  // the picture pixel at the corner

   ImVec2 toScreen(Vec2 p) const
   {
      return {corner.x + static_cast<float>(p.x - shownFrom.x) * scale, corner.y + static_cast<float>(p.y - shownFrom.y) * scale};
   }
};

// Where a picture of `width` x `height` fits into a pane, centred, as large as it goes.
ImVec2 fitIntoPane(ImVec2 paneMin, ImVec2 paneSize, int width, int height, float& scale);

void drawPaneBackground(ImVec2 min, ImVec2 size);

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b);

// The bone names of `rig` for an ImGui combo, `noneLabel` first.
std::string boneChoices(const Rig& rig, const char* noneLabel);
