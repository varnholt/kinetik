#pragma once

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>

#include "core/key_edits.h"
#include "editor/filmstrip.h"
#include "editor/panel.h"

class Editor;
struct Animation;

// Playback controls, the cycle tools, and a sheet of the frames: a ruler, a filmstrip of sprite
// frames and the key rows (dopesheet), with the row names and the filmstrip kept in view.
enum class RowKind
{
   Summary,
   Bone,
   BoneChannel,  // rotate, translate or scale of an expanded bone
   Slot,
   Ik,
   Path,
   Slider,     // the frame and amount of a slider
   Transform,  // the mixes of a transform constraint
   Physics,    // the physics keys (sway settings and resets) of one constraint
   Color,
   DrawOrder,
   Event,
   Deform,   // pushed mesh or path points of a slot
   Sequence  // the images a slot's sequence pictures show
};

// One row of the key sheet: its name and its keys.
struct KeyRow
{
   std::string label;
   std::vector<KeyRef> keys;
   RowKind kind = RowKind::Bone;
   int index = -1;  // bone, slot, constraint or event
   bool isExpanded = false;

   // The frames that hold keys, each once.
   std::vector<int> frames() const;
   KeySelection keysOn(int frame) const;
};

class TimelinePanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Bottom;
   }

   static constexpr const char* windowName = "Timeline";

   void draw(Editor& editor) override;

private:
   // Where the parts of the sheet are on screen this frame.
   struct SheetLayout
   {
      ImVec2 origin;   // top-left of the visible sheet
      ImVec2 visible;  // visible size, without scroll bars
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

      // The frame under a point on screen, also before frame 0 and past the loop end.
      int frameUnder(float x) const
      {
         return static_cast<int>(std::floor((x - frameX(0)) / cellWidth));
      }

      // The frame (0 to the loop end) and the row under a point on screen.
      int frameAt(float x, int frameCount) const
      {
         return std::clamp(frameUnder(x), 0, frameCount);
      }

      int rowAt(float y) const
      {
         return static_cast<int>(std::floor((y - rowY(0)) / rowHeight));
      }
   };

   void drawControls(Editor& editor, Animation& animation);
   void drawTransport(Editor& editor);
   void drawTiming(Editor& editor, Animation& animation);
   void drawCycleTools(Editor& editor);
   void drawViewControls();
   void zoomFrames(float steps);
   SheetLayout computeLayout(Editor& editor, const Animation& animation) const;
   void drawSheet(Editor& editor, Animation& animation);
   void scrollToSelectedRow(const Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout);
   void drawSoundCorner(Editor& editor, const SheetLayout& layout);
   void drawWaveforms(ImDrawList* draw, Editor& editor, const Animation& a, const KeyRow& row, const SheetLayout& layout, float rowTop)
      const;
   void drawRows(
      Editor& editor,
      const Animation& animation,
      const std::vector<KeyRow>& rows,
      const KeySelection& selection,
      const SheetLayout& layout
   );
   void drawHeader(Editor& editor, const Animation& animation, const SheetLayout& layout);
   void drawLabels(Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout);
   void handleSheetMouse(Editor& editor, Animation& animation, const std::vector<KeyRow>& rows, const SheetLayout& layout, bool hovered);
   void handleLabelClick(Editor& editor, const KeyRow& row, float mouseX, const SheetLayout& layout);
   void handleKeyClick(Editor& editor, const KeySelection& clicked);
   void startKeyDrag(Editor& editor, int frame);
   void finishDrag(Editor& editor, Animation& animation, const std::vector<KeyRow>& rows, const SheetLayout& layout, int mouseFrame);
   void drawMarquee(const SheetLayout& layout) const;
   int keyDragFrame(const Animation& animation, const SheetLayout& layout) const;
   KeySelection applyKeyDrag(Animation& animation, const KeySelection& selection, int mouseFrame) const;
   void drawKeyMenu(Editor& editor, Animation& animation);

   enum class Drag
   {
      None,
      Scrub,
      Marquee,
      MoveKeys,
      StretchKeys  // Alt+drag: retimes the selection around its other end
   };

   Drag _drag = Drag::None;
   int _dragStartFrame = 0;
   int _stretchPivotFrame = 0;
   ImVec2 _marqueeStart;  // in sheet coordinates, so it stays put while the sheet scrolls
   std::set<int> _expandedBones;
   int _scrolledToBone = -1;  // the bone whose row the sheet last scrolled to
   const Animation* _selectionAnimation = nullptr;
   float _cellWidth = 0;       // 0: the frames fill the panel's width
   float _shownCellWidth = 0;  // the width the frames were last drawn at, zoomed or fitted
   Filmstrip _filmstrip;
};
