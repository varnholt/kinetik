#include "editor/mask_overlay.h"

#include "core/masks.h"
#include "editor/editor.h"
#include "editor/theme.h"

bool MaskOverlay::isVisible(Editor& editor) const
{
   return editor.view.showMasks;
}

// Without a fill: what shows through the mask is what matters.
OutlineOverlay::Look MaskOverlay::look() const
{
   return {theme::colors().mask, theme::colors().maskCorner, 0};
}

const char* MaskOverlay::noun() const
{
   return "mask";
}

std::vector<PlacedOutline> MaskOverlay::shownOutlines(Editor& editor) const
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.shownPose();
   return visibleMasks(rig, pose, solveWorld(rig, pose, editor.shownSkin()));
}

void MaskOverlay::moveCorner(Editor& editor, const PlacedOutline& outline, int corner, Vec2 to)
{
   editor.moveMaskCorner(outline.slot, outline.name, corner, to);
}

void MaskOverlay::insertCorner(Editor& editor, const PlacedOutline& outline, int cornerBefore, Vec2 at)
{
   editor.insertMaskCorner(outline.slot, outline.name, cornerBefore, at);
}

void MaskOverlay::removeCorner(Editor& editor, const PlacedOutline& outline, int corner)
{
   editor.removeMaskCorner(outline.slot, outline.name, corner);
}
