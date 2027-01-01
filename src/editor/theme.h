#pragma once

#include <imgui.h>

#include "editor/appearance.h"

// The editor's look: every interface colour, spacing, rounding and the fonts, used by every panel.
// The colours come in a dark and a light set; the artist picks one, the text size and the accent
// colour (see appearance.h). Renders and exports never use these colours.
namespace theme
{
struct Palette
{
   // Surfaces, from the window behind the panels to the fields on them.
   ImVec4 appBackground;
   ImVec4 panelBackground;
   ImVec4 raisedBackground;  // popups, menus, table headers
   ImVec4 fieldBackground;
   ImVec4 fieldHovered;
   ImVec4 fieldActive;
   ImVec4 border;

   ImVec4 text;
   ImVec4 textDim;
   ImVec4 textFaint;
   ImVec4 checkMark;

   // The one accent colour, filled in from the artist's choice, and what is drawn on it.
   ImVec4 accent;
   ImVec4 accentHovered;
   ImVec4 accentActive;
   ImVec4 accentSoft;
   ImVec4 onAccent;

   // Colours that carry a meaning.
   ImVec4 record;
   ImVec4 recordSoft;
   ImVec4 key;
   ImVec4 success;
   ImVec4 warning;
   ImVec4 danger;

   // Thin lines and hover tints over a surface (light on dark, dark on light), and shadows.
   ImVec4 contrast;
   ImVec4 shadow;

   // The stage: around the sprite cell, inside it, and the tool bars floating over it.
   ImVec4 stageBackground;
   ImVec4 canvasBackground;
   ImVec4 floatingBackground;
   ImVec4 sheetBackground;  // the timeline's key sheet
   ImVec4 pixelPreviewBackground;

   // What is drawn over the character on the stage.
   ImVec4 bone;
   ImVec4 selection;
   ImVec4 hover;
   ImVec4 ikTarget;
   ImVec4 handleFill;
   ImVec4 pointOutline;
   ImVec4 meshWire;
   ImVec4 meshPoint;
   ImVec4 path;
   ImVec4 pathHandle;
   ImVec4 hitbox;
   ImVec4 hitboxCorner;
   ImVec4 mask;
   ImVec4 maskCorner;
   ImVec4 deformPoint;
   ImVec4 deformPushed;
   ImVec4 motionEarlier;  // motion path before the current frame
   ImVec4 motionLater;
   ImVec4 motionEvened;  // frames that were evened out

   // Onion skin tints: earlier frames red, later frames green.
   ImVec4 onionBefore;
   ImVec4 onionAfter;
};

constexpr ImVec4 transparent{0, 0, 0, 0};

// The colours of the theme in use.
const Palette& colors();

// Base sizes in pixels at 100 % display scale and text size.
constexpr float fontSize = 15.0f;
constexpr float iconSize = 13.5f;
constexpr float titleFontSize = 22.0f;

// Uses the appearance, on a display with the given scale (1.0 = 96 dpi). `isSystemDark` decides
// "follow system". Call between frames: it makes the fonts again when the size changed or new
// letters arrived (see fallback_letters.h); the renderer uploads them by itself.
void use(const Appearance& appearance, float displayScale, bool isSystemDark);

// The scale `use` set: display scale times text size. Panels multiply their fixed sizes with it.
float scale();
inline float px(float size)
{
   return size * scale();
}

ImFont* boldFont();
ImFont* titleFont();

// The colour packed for drawing; `alpha` scales its opacity.
ImU32 color(const ImVec4& c, float alpha = 1.0f);
// The colour with its opacity scaled, for style colours.
ImVec4 faded(const ImVec4& c, float alpha);
}  // namespace theme
