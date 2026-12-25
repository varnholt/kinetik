#pragma once

#include <optional>

#include <imgui.h>

#include "editor/panel.h"

class Editor;
struct CellLayout;

// The sprite result at the largest whole zoom that fits, next to or over the game's own frame,
// with the sprite at real size below. Its settings popover holds the pixel conversion and the
// reference sheet. Open for projects that make pixel art; the artist can close and open it.
class PixelPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Right;
   }

   static constexpr const char* windowName = "Pixel preview";

   void draw(Editor& editor) override;

   bool isOpen() const
   {
      return _isOpen;
   }

   // Opening brings it to the front of its dock.
   void setOpen(bool isOpen);

private:
   enum class ReferenceMode
   {
      SideBySide,
      Overlay,
      Hidden
   };

   void drawHeader(Editor& editor);
   void drawReferencePicker(Editor& editor, float width);
   void drawSettings(Editor& editor);
   void drawReferenceSettings(Editor& editor);
   void drawPreview(Editor& editor, ImVec2 size);
   void handleZoomInput(const CellLayout& cell, int panes, ImVec2 size);
   void drawSpritePane(Editor& editor, ImDrawList* draw, ImVec2 pane, ImVec2 spriteSize, ImU32 background);
   void drawActualSize(Editor& editor, const CellLayout& cell);
   int fittingZoom(const CellLayout& cell, int panes, ImVec2 area) const;

   bool _isOpen = false;  // opens with a project that makes pixel art
   bool _isFrontRequested = false;
   ReferenceMode _referenceMode = ReferenceMode::SideBySide;
   int _zoomOverride = 0;  // 0: largest whole zoom that fits
   bool _showActualSize = true;
   // Behind the sprites: the theme's until the artist picks one.
   ImVec4 background() const;
   std::optional<ImVec4> _chosenBackground;
   char _filter[64] = {};
};
