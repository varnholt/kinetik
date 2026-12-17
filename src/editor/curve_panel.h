#pragma once

#include <optional>

#include <imgui.h>

#include "core/curves.h"

class Editor;
struct Animation;

// The Graph: the selected bone's channels as value over time. Dragging a bezier handle shapes
// how the value moves from one key to the next; right-click a segment for an easing preset.
class CurvePanel
{
public:
   static constexpr const char* windowName = "Graph";

   void draw(Editor& editor);
   // Whether the panel was on screen this frame (not a hidden tab).
   bool isShown() const
   {
      return _isShown;
   }

   // Where the graph is on screen and which frames it shows.
   struct GraphView
   {
      ImVec2 min;
      ImVec2 max;
      double firstFrame = 0;
      double frameSpan = 1;

      float x(double frame) const;
      double frameAt(float screenX) const;
   };

   // The values one channel spans, mapped onto the graph's height.
   struct ValueRange
   {
      double low = 0;
      double high = 1;

      float y(const GraphView& view, double value) const;
      double valueAt(const GraphView& view, float screenY) const;
   };

private:
   struct HandleDrag
   {
      int keyIndex = 0;
      Handle handle = Handle::Out;
   };

   void drawContent(Editor& editor);
   void drawToolbar(const Animation& animation);
   void drawChannelList(const std::vector<CurveChannel>& channels);
   void drawGraph(Editor& editor, Animation& animation, BoneTimelines& timelines, const std::vector<CurveChannel>& channels);
   void drawGrid(Editor& editor, const Animation& animation, const GraphView& view) const;
   void drawChannel(const BoneTimelines& timelines, CurveChannel channel, const GraphView& view, const ValueRange& range, bool isActive)
      const;
   void drawHandles(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range);
   void handleViewMouse(Editor& editor, const Animation& animation, const GraphView& view, bool hovered);
   void drawSegmentMenu(Editor& editor, BoneTimelines& timelines);

   CurveChannel _activeChannel = CurveChannel::Rotate;
   double _firstFrame = 0;
   double _frameSpan = 0;  // 0: fit the whole animation
   std::optional<HandleDrag> _drag;
   int _menuKeyIndex = -1;
   bool _isScrubbing = false;
   bool _isShown = false;
};
