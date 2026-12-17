#pragma once

#include <map>
#include <optional>
#include <variant>
#include <vector>

#include <imgui.h>

#include "core/curves.h"
#include "editor/panel.h"

class Editor;
struct Animation;

// The Graph: channels of the selected bone (and of bones pinned to the Graph) as value over
// time. Dragging a bezier handle or the curve itself shapes how a value moves from one key to
// the next; clicking another curve edits that one; right-click a key for an easing preset.
class CurvePanel : public Panel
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

   static constexpr const char* windowName = "Graph";

   void draw(Editor& editor) override;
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
      float plotHeight() const;  // the height curves use, without the air above and below
   };

   // The values shown over the graph's height.
   struct ValueRange
   {
      double low = 0;
      double high = 1;

      float y(const GraphView& view, double value) const;
      double valueAt(const GraphView& view, float screenY) const;
   };

   // Channels in the same unit (degrees, pixels, scale factor) share one value range, so curves
   // of different bones compare at a glance.
   enum class ValueUnit
   {
      Degrees,
      Pixels,
      Factor
   };

private:
   // One curve on the graph: a channel of a bone.
   struct CurveId
   {
      int bone = -1;
      CurveChannel channel = CurveChannel::Rotate;

      friend bool operator==(const CurveId&, const CurveId&) = default;
   };

   struct HandleDrag
   {
      int keyIndex = 0;
      Handle handle = Handle::Out;
   };

   // Pulling the curve between two keys: it follows the mouse from where it was grabbed.
   struct BendDrag
   {
      int keyIndex = 0;
      Curve original;
      double grabTime = 0.5;  // normalized time within the segment
      double grabFrame = 0;
      double grabValue = 0;
      bool hasStarted = false;  // the undo step begins once the mouse moves
   };

   using Ranges = std::map<ValueUnit, ValueRange>;

   void drawContent(Editor& editor);
   void drawToolbar(const Animation& animation);
   void drawChannelList(Editor& editor, Animation& animation);
   void drawBoneHeader(Editor& editor, int bone);
   void drawLinkButton(Editor& editor, BoneTimelines& timelines, CurveChannel channel);
   void drawGraph(Editor& editor, Animation& animation);
   void drawGrid(Editor& editor, const Animation& animation, const GraphView& view) const;
   void drawValueLabels(const GraphView& view, const ValueRange& range) const;
   void drawCurve(const BoneTimelines& timelines, CurveChannel channel, const GraphView& view, const ValueRange& range, float alpha) const;
   void drawKeys(const BoneTimelines& timelines, CurveChannel channel, const GraphView& view, const ValueRange& range, bool isActive) const;
   void drawHandles(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range, bool isHovered);
   void dragHandleToMouse(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range);
   void dragBendToMouse(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range);
   bool startBend(const BoneTimelines& timelines, double frame, double value);
   void handleGraphClick(Editor& editor, Animation& animation, const GraphView& view, const Ranges& ranges, bool isHovered);
   void handleViewMouse(Editor& editor, const Animation& animation, const GraphView& view, bool isHovered);
   void drawSegmentMenu(Editor& editor, BoneTimelines& timelines);

   void updateShownBones(const Editor& editor, const Animation& animation);
   Ranges fittedRanges(const Animation& animation) const;
   ValueRange zoomed(const ValueRange& fitted) const;
   std::optional<CurveId> curveNear(const Animation& animation, const GraphView& view, const Ranges& ranges) const;
   bool isDragging() const;
   bool isFramingAll() const;
   void frameAll();

   CurveChannel _activeChannel = CurveChannel::Rotate;
   int _activeBone = -1;     // the selected bone, if it has keys
   std::vector<int> _bones;  // shown: the selected bone, then the pinned ones
   std::vector<int> _pinnedBones;
   double _firstFrame = 0;
   double _frameSpan = 0;  // 0: fit the whole animation
   // The part of the fitted values shown, as shares of it: 0 and 1 fit everything.
   double _valueLow = 0;
   double _valueHigh = 1;
   std::variant<std::monostate, HandleDrag, BendDrag> _drag;
   Ranges _fittedRanges;  // kept while dragging, so a handle cannot push the graph away under the mouse
   int _menuKeyIndex = -1;
   bool _isScrubbing = false;
   bool _isShown = false;
};
