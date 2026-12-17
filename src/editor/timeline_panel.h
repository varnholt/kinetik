#pragma once

#include <string>
#include <vector>

#include <imgui.h>

class Editor;
struct Animation;

// Playback controls, the cycle tools, and a sheet of the frames: a ruler, a filmstrip of sprite
// frames and the key rows (dopesheet), with the row names and the filmstrip kept in view.
enum class RowKind
{
   Summary,
   Bone,
   Slot,
   Ik
};

// One row of the key sheet: its name and the frames that hold keys.
struct KeyRow
{
   std::string label;
   std::vector<int> frames;
   RowKind kind = RowKind::Bone;
   int index = -1;  // bone, slot or constraint
};

class TimelinePanel
{
public:
   static constexpr const char* windowName = "Timeline";

   void draw(Editor& editor);

private:
   // Where the parts of the sheet are on screen this frame.
   struct SheetLayout
   {
      ImVec2 origin;       // top-left of the visible sheet
      ImVec2 visible;      // visible size, without scroll bars
      ImVec2 scroll;
      float labelWidth = 0;
      float rulerHeight = 0;
      float thumbHeight = 0;
      float headerHeight = 0;
      float rowHeight = 0;
      float cellWidth = 0;
      // The part of the sprite cell shown in the filmstrip, and its width over height.
      ImVec2 thumbUvMin{0, 0};
      ImVec2 thumbUvMax{1, 1};
      float thumbAspect = 1;

      float frameX(int frame) const
      {
         return origin.x + labelWidth + frame * cellWidth - scroll.x;
      }

      float rowY(int row) const
      {
         return origin.y + headerHeight + row * rowHeight - scroll.y;
      }
   };

   void drawControls(Editor& editor, Animation& animation);
   void drawTransport(Editor& editor);
   void drawTiming(Editor& editor, Animation& animation);
   void drawCycleTools(Editor& editor);
   void drawViewControls();
   SheetLayout computeLayout(Editor& editor, const Animation& animation) const;
   void drawSheet(Editor& editor, Animation& animation);
   void drawRows(Editor& editor, const Animation& animation, const std::vector<KeyRow>& rows, const SheetLayout& layout);
   void drawHeader(Editor& editor, const Animation& animation, const SheetLayout& layout);
   void drawLabels(Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout);
   void handleSheetMouse(Editor& editor, Animation& animation, const std::vector<KeyRow>& rows, const SheetLayout& layout, bool hovered);
   void drawKeyMenu(Editor& editor, Animation& animation);

   int _dragFromFrame = -1;
   bool _isScrubbing = false;
   float _cellWidth = 0;  // 0: the frames fill the panel's width
};
