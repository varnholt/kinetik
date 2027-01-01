#include "editor/hitbox_overlay.h"

#include "core/hitboxes.h"
#include "editor/editor.h"
#include "editor/theme.h"

namespace
{
constexpr float hitboxFillShare = 0.18f;

// A point in rig space, in the bone space of the slot's bone on the frame shown.
Vec2 toBoneSpace(Editor& editor, int slot, Vec2 rigPoint)
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.shownPose(), editor.shownSkin());
   return world.bones[rig.slots[slot].bone].inverse().apply(rigPoint);
}

// The hitbox's corners in its bone's space, or none when it is gone.
std::vector<Vec2> cornersOf(Editor& editor, const PlacedOutline& outline)
{
   const BoundingBoxAttachment* box = editor.rig().findBoundingBox(outline.slot, outline.name);
   return (box == nullptr) ? std::vector<Vec2>() : box->vertices;
}
}  // namespace

bool HitboxOverlay::isVisible(Editor& editor) const
{
   return editor.view.showHitboxes;
}

// Spine draws bounding boxes green; games' hitbox views mostly do too.
OutlineOverlay::Look HitboxOverlay::look() const
{
   return {theme::colors().hitbox, theme::colors().hitboxCorner, hitboxFillShare};
}

const char* HitboxOverlay::noun() const
{
   return "hitbox";
}

std::vector<PlacedOutline> HitboxOverlay::shownOutlines(Editor& editor) const
{
   // As drawn: with the sway of the frame shown.
   const Rig& rig = editor.rig();
   const Pose& pose = editor.shownPose();
   return visibleHitboxes(rig, pose, solveWorld(rig, pose, editor.shownSkin()));
}

void HitboxOverlay::moveCorner(Editor& editor, const PlacedOutline& outline, int corner, Vec2 to)
{
   std::vector<Vec2> corners = cornersOf(editor, outline);
   if (corner < static_cast<int>(corners.size()))
   {
      corners[corner] = toBoneSpace(editor, outline.slot, to);
      editor.setHitboxCorners(outline.slot, outline.name, corners);
   }
}

void HitboxOverlay::insertCorner(Editor& editor, const PlacedOutline& outline, int cornerBefore, Vec2 at)
{
   std::vector<Vec2> corners = cornersOf(editor, outline);
   corners.insert(corners.begin() + cornerBefore + 1, toBoneSpace(editor, outline.slot, at));
   editor.setHitboxCorners(outline.slot, outline.name, corners);
}

void HitboxOverlay::removeCorner(Editor& editor, const PlacedOutline& outline, int corner)
{
   std::vector<Vec2> corners = cornersOf(editor, outline);
   corners.erase(corners.begin() + corner);
   editor.setHitboxCorners(outline.slot, outline.name, corners);
}
