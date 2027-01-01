#pragma once

#include "editor/outline_overlay.h"

// Hitboxes on the stage, with corners to drag.
class HitboxOverlay : public OutlineOverlay
{
protected:
   bool isVisible(Editor& editor) const override;
   Look look() const override;
   const char* noun() const override;
   std::vector<PlacedOutline> shownOutlines(Editor& editor) const override;
   void moveCorner(Editor& editor, const PlacedOutline& outline, int corner, Vec2 to) override;
   void insertCorner(Editor& editor, const PlacedOutline& outline, int cornerBefore, Vec2 at) override;
   void removeCorner(Editor& editor, const PlacedOutline& outline, int corner) override;
};
