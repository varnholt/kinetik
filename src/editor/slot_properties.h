#pragma once

#include <optional>
#include <string>

#include <imgui.h>

#include "core/rig.h"

class Editor;

// The Properties panel's sections for slots: the colour and blend mode of the selected bone's parts, their
// hitboxes and masks, and the draw order of all parts on this frame.
class SlotProperties
{
public:
   void drawColors(Editor& editor);
   void drawDrawOrder(Editor& editor);
   void drawHitboxes(Editor& editor);
   void drawMasks(Editor& editor);

private:
   void drawColorRow(Editor& editor, int slot, const Color& color);
   // Tint black: on or off for the part, and its colour on this frame (keyed while animating).
   void drawTintBlackRow(Editor& editor, int slot, const std::optional<Color>& dark);
   void drawBlendRow(Editor& editor, int slot);
   void drawShownToggle(Editor& editor, int slot, const std::string& name);
   bool drawMask(Editor& editor, int slot, const ClippingAttachment& mask);
   void drawMaskedPart(Editor& editor, const char* label, const char* help, int& part);
   void drawOrderButtons(Editor& editor);
   void drawOrderList(Editor& editor, const DrawOrder& order);

   bool _hasPickerChange = false;  // the open colour picker has recorded its undo step
   std::string _namedMask;         // the mask whose name is being typed
   std::string _maskName;
   int _orderScrolledTo = -2;  // the bone the draw order list last scrolled to; -1 is none
};
