#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/animation.h"
#include "core/frame_metadata.h"
#include "core/image.h"
#include "core/project.h"

// One exported animation in one facing direction.
struct SheetRow
{
   std::string name;
   std::vector<Image> frames;
   std::vector<int> durationsMs;
   std::vector<FrameMetadata> metadata;  // per frame; may be empty when no frame has any
   CellLayout cell;
   LoopMode loopMode = LoopMode::Loop;
};

// A sprite sheet: one row per animation, frames left to right.
struct PackedSheet
{
   Image image;
   std::vector<int> rowY;  // top of each row
};

PackedSheet packRows(const std::vector<SheetRow>& rows);

// Renders the chosen animations, as `skin` shows them, into sheet rows: the drawn direction and,
// if wanted, the mirrored one. Names get `_r` / `_l` when both directions are exported.
// `onAnimationDrawn`, when given, is called after each animation.
std::vector<SheetRow> buildSheetRows(
   const Project& project,
   const std::vector<const Animation*>& animations,
   int skin,
   const std::function<void()>& onAnimationDrawn = {}
);
