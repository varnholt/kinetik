#pragma once

#include <optional>
#include <vector>

#include "core/image.h"
#include "motion/body_track.h"

// A person's build read from the outline of a drawing: for figures the pose model does not take
// for a person (simple or stylised ones), and to check the arms it finds on big-headed ones.
// Works on a figure drawn upright and facing us, with two legs apart at the bottom, a head on top
// and arms that stand out from the body. Positions are canvas pixels (x to the right, y down).

struct FigureOutline
{
   BodyFrame joints;            // head top, neck, shoulders, elbows, wrists, hips, knees, ankles
   std::vector<Vec2> leftArm;   // the drawn pixels of the character's left arm (the picture's right)
   std::vector<Vec2> rightArm;  // and of its right arm; empty when an arm does not stand out
};

// The figure's build, or nothing when the picture does not show two legs below a body.
std::optional<FigureOutline> readFigureOutline(const Image& picture);

// Replaces each arm of `joints` whose elbow or wrist does not lie on the arm the outline shows on
// that side with the outline's shoulder, elbow and wrist. The sides follow `joints`' hips, which
// may see the figure from behind. Arms the outline did not find stay.
void takeArmsFromOutline(BodyFrame& joints, const FigureOutline& outline);
