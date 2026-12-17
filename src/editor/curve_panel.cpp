#include "editor/curve_panel.h"

#include <cmath>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float channelListWidth = 110.0f;
constexpr float graphPadding = 14.0f;  // air above and below the curves, and left of frame 0
constexpr int samplesPerFrame = 8;
constexpr float keyRadius = 4.0f;
constexpr float handleRadius = 3.5f;
constexpr float handleGrabRadius = 7.0f;
constexpr float curveThickness = 2.0f;
constexpr float dimCurveAlpha = 0.35f;
constexpr double zoomStep = 1.15;
constexpr double minimumFrameSpan = 2.0;
constexpr double flatRangeMargin = 1.0;  // value units around a channel that does not move
constexpr double rangeMarginShare = 0.08;
constexpr int gridLabelEvery = 5;
constexpr const char* channelLabelIndent = "     ";  // room for the colour dot

const ImVec4& channelColor(CurveChannel channel)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
         return theme::accent;
      case CurveChannel::TranslateX:
         return theme::danger;
      case CurveChannel::TranslateY:
         return theme::success;
      case CurveChannel::ScaleX:
         return theme::warning;
      case CurveChannel::ScaleY:
         return theme::text;
   }
   return theme::text;
}

// Where a segment's handle sits in frames and values.
ImVec2 handleTarget(const ChannelKey& from, const ChannelKey& to, Handle handle)
{
   const size_t first = (handle == Handle::Out) ? 0 : 2;
   const Curve& c = from.curve;
   const bool isBezier = c.type == CurveType::Bezier;
   const double x = isBezier ? c.handles[first] : ((handle == Handle::Out) ? 1.0 / 3.0 : 2.0 / 3.0);
   const double y = isBezier ? c.handles[first + 1] : x;
   return {static_cast<float>(from.frame + x * (to.frame - from.frame)), static_cast<float>(from.value + y * (to.value - from.value))};
}

// The values the channel passes through, its keys and its handles, with some air around them.
CurvePanel::ValueRange fittedRange(const BoneTimelines& timelines, CurveChannel channel, int lastFrame)
{
   double low = channelValueAt(timelines, channel, 0);
   double high = low;
   for (int s = 0; s <= lastFrame * samplesPerFrame; ++s)
   {
      const double v = channelValueAt(timelines, channel, static_cast<double>(s) / samplesPerFrame);
      low = std::min(low, v);
      high = std::max(high, v);
   }
   const std::vector<ChannelKey> keys = channelKeys(timelines, channel);
   for (size_t i = 0; i + 1 < keys.size(); ++i)
   {
      for (Handle h : {Handle::Out, Handle::In})
      {
         const double v = handleTarget(keys[i], keys[i + 1], h).y;
         low = std::min(low, v);
         high = std::max(high, v);
      }
   }
   const double margin = (high - low > 0) ? (high - low) * rangeMarginShare : flatRangeMargin;
   return {low - margin, high + margin};
}
}  // namespace

float CurvePanel::GraphView::x(double frame) const
{
   return min.x + static_cast<float>((frame - firstFrame) / frameSpan) * (max.x - min.x);
}

double CurvePanel::GraphView::frameAt(float screenX) const
{
   return firstFrame + (screenX - min.x) / (max.x - min.x) * frameSpan;
}

float CurvePanel::ValueRange::y(const GraphView& view, double value) const
{
   const float padding = theme::px(graphPadding);
   const float height = view.max.y - view.min.y - padding * 2;
   return view.max.y - padding - static_cast<float>((value - low) / (high - low)) * height;
}

double CurvePanel::ValueRange::valueAt(const GraphView& view, float screenY) const
{
   const float padding = theme::px(graphPadding);
   const float height = view.max.y - view.min.y - padding * 2;
   return low + (view.max.y - padding - screenY) / height * (high - low);
}

void CurvePanel::draw(Editor& editor)
{
   const bool isOpen = ImGui::Begin(windowName, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   // A docked window behind another tab can still report open on the frames it appears.
   const ImGuiWindow* window = ImGui::GetCurrentWindow();
   _isShown = isOpen && (!window->DockIsActive || window->DockTabIsVisible);
   if (_isShown)
   {
      drawContent(editor);
   }
   ImGui::End();
}

void CurvePanel::drawContent(Editor& editor)
{
   Animation* a = editor.animation();
   if (a == nullptr)
   {
      ui::emptyState(ICON_FA_CHART_LINE, "Setup pose", "Pick an animation to shape its motion.");
      return;
   }
   const auto timelines = a->bones.find(editor.selectedBone());
   if (timelines == a->bones.end())
   {
      ui::emptyState(ICON_FA_CHART_LINE, "No keyed bone selected", "Select a bone with keys to see how its values move over time.");
      return;
   }
   const std::vector<CurveChannel> channels = keyedChannels(timelines->second);
   if (std::ranges::find(channels, _activeChannel) == channels.end())
   {
      _activeChannel = channels.front();
   }
   drawToolbar(*a);
   drawChannelList(channels);
   ImGui::SameLine();
   drawGraph(editor, *a, timelines->second, channels);
}

void CurvePanel::drawToolbar(const Animation& a)
{
   if (ui::toggleButton(ICON_FA_LEFT_RIGHT, _frameSpan <= 0, "Fit all frames into the width"))
   {
      _frameSpan = 0;
   }
   ImGui::SameLine();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
   ui::iconButton(
      ICON_FA_CIRCLE_QUESTION,
      "Each line is one value of the selected bone over time.\n"
      "Click a key to show its handles; drag a handle to shape the motion.\n"
      "Right-click a key for an easing preset.\n"
      "Click a channel name to edit its curve.\n"
      "Move and scale keys hold x and y together: both share the curve.\n"
      "Ctrl+wheel zooms, Shift+wheel or the middle mouse button pans."
   );
   ImGui::PopStyleColor();
   ImGui::SameLine();
   ImGui::AlignTextToFramePadding();
   ImGui::TextColored(theme::textFaint, "%s, %d frames", a.name.c_str(), a.frameCount);
}

void CurvePanel::drawChannelList(const std::vector<CurveChannel>& channels)
{
   ImGui::BeginChild("channels", {theme::px(channelListWidth), 0});
   for (CurveChannel channel : channels)
   {
      const bool isActive = channel == _activeChannel;
      ImGui::PushStyleColor(ImGuiCol_Text, isActive ? theme::text : theme::textDim);
      const std::string label = std::string(channelLabelIndent) + curveChannelLabel(channel);
      if (ImGui::Selectable(label.c_str(), isActive))
      {
         _activeChannel = channel;
      }
      ImGui::PopStyleColor();
      // The dot in the channel's colour.
      const ImVec2 itemMin = ImGui::GetItemRectMin();
      const float dot = ImGui::GetFontSize() * 0.3f;
      ImGui::GetWindowDrawList()->AddCircleFilled(
         {itemMin.x + ImGui::GetFontSize() * 0.6f, itemMin.y + ImGui::GetTextLineHeight() * 0.5f}, dot, theme::color(channelColor(channel))
      );
   }
   ImGui::EndChild();
}

void CurvePanel::drawGraph(Editor& editor, Animation& a, BoneTimelines& timelines, const std::vector<CurveChannel>& channels)
{
   GraphView view;
   view.min = ImGui::GetCursorScreenPos();
   const ImVec2 size = ImGui::GetContentRegionAvail();
   view.max = {view.min.x + std::max(1.0f, size.x), view.min.y + std::max(1.0f, size.y)};
   const double padFrames = theme::px(graphPadding) / std::max(1.0f, size.x) * a.frameCount;
   view.firstFrame = (_frameSpan > 0) ? _firstFrame : -padFrames;
   view.frameSpan = (_frameSpan > 0) ? _frameSpan : (a.frameCount + padFrames * 2);

   ImGui::InvisibleButton(
      "graph", {view.max.x - view.min.x, view.max.y - view.min.y}, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight
   );
   const bool hovered = ImGui::IsItemHovered();

   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(view.min, view.max, true);
   drawGrid(editor, a, view);
   for (CurveChannel channel : channels)
   {
      if (channel != _activeChannel)
      {
         drawChannel(timelines, channel, view, fittedRange(timelines, channel, a.frameCount), false);
      }
   }
   const ValueRange activeRange = fittedRange(timelines, _activeChannel, a.frameCount);
   drawChannel(timelines, _activeChannel, view, activeRange, true);
   drawHandles(editor, timelines, view, activeRange);
   draw->PopClipRect();

   handleViewMouse(editor, a, view, hovered);
   drawSegmentMenu(editor, timelines);
}

void CurvePanel::drawGrid(Editor& editor, const Animation& a, const GraphView& view) const
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(view.min, view.max, theme::color(theme::appBackground));
   for (int f = 0; f <= a.frameCount; ++f)
   {
      const float x = view.x(f);
      const bool isLabeled = (f % gridLabelEvery) == 0;
      draw->AddLine({x, view.min.y}, {x, view.max.y}, IM_COL32(255, 255, 255, isLabeled ? 14 : 6));
      if (isLabeled || (f == a.frameCount))
      {
         draw->AddText({x + theme::px(3), view.min.y + theme::px(2)}, theme::color(theme::textFaint), std::to_string(f).c_str());
      }
   }
   // The loop end is never shown: the cycle blends into it.
   draw->AddRectFilled({view.x(a.frameCount), view.min.y}, view.max, IM_COL32(0, 0, 0, 60));
   const float frameX = view.x(editor.frame());
   draw->AddLine({frameX, view.min.y}, {frameX, view.max.y}, theme::color(theme::accent, 0.8f), 1.5f);
}

void CurvePanel::drawChannel(
   const BoneTimelines& timelines,
   CurveChannel channel,
   const GraphView& view,
   const ValueRange& range,
   bool isActive
) const
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImU32 color = theme::color(channelColor(channel), isActive ? 1.0f : dimCurveAlpha);
   const std::vector<ChannelKey> keys = channelKeys(timelines, channel);
   const int first = static_cast<int>(std::floor(std::max(view.firstFrame, 0.0)));
   const int last = static_cast<int>(std::ceil(view.firstFrame + view.frameSpan));
   std::vector<ImVec2> points;
   for (int s = first * samplesPerFrame; s <= last * samplesPerFrame; ++s)
   {
      const double frame = static_cast<double>(s) / samplesPerFrame;
      points.push_back({view.x(frame), range.y(view, channelValueAt(timelines, channel, frame))});
   }
   draw->AddPolyline(points.data(), static_cast<int>(points.size()), color, ImDrawFlags_None, theme::px(curveThickness));
   for (const ChannelKey& key : keys)
   {
      const ImVec2 c{view.x(key.frame), range.y(view, key.value)};
      draw->AddCircleFilled(c, theme::px(keyRadius) + 1, IM_COL32(0, 0, 0, 160));
      draw->AddCircleFilled(c, theme::px(keyRadius), isActive ? theme::color(theme::key) : color);
   }
}

void CurvePanel::drawHandles(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const std::vector<ChannelKey> keys = channelKeys(timelines, _activeChannel);
   const ImVec2 mouse = ImGui::GetMousePos();
   const float grab = theme::px(handleGrabRadius);
   const bool canGrab = ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !_drag;
   for (int i = 0; i + 1 < std::ssize(keys); ++i)
   {
      // A held value, or one that does not change, has no shape to drag.
      if ((keys[i].curve.type == CurveType::Stepped) || (keys[i].value == keys[i + 1].value))
      {
         continue;
      }
      for (Handle h : {Handle::Out, Handle::In})
      {
         // Only the current key's handles show, so the graph stays readable.
         const ChannelKey& anchor = (h == Handle::Out) ? keys[i] : keys[i + 1];
         if (anchor.frame != editor.frame())
         {
            continue;
         }
         const ImVec2 target = handleTarget(keys[i], keys[i + 1], h);
         const ImVec2 p{view.x(target.x), range.y(view, target.y)};
         const ImVec2 a{view.x(anchor.frame), range.y(view, anchor.value)};
         const bool isNear = (std::abs(mouse.x - p.x) <= grab) && (std::abs(mouse.y - p.y) <= grab);
         const bool isDragged = _drag && (_drag->keyIndex == i) && (_drag->handle == h);
         const ImU32 color = theme::color((isNear || isDragged) ? theme::accentHovered : theme::textDim);
         draw->AddLine(a, p, color);
         draw->AddCircleFilled(p, theme::px(handleRadius), color);
         if (canGrab && isNear)
         {
            editor.beginEdit("shape curve");
            _drag = HandleDrag{i, h};
         }
      }
   }
   if (!_drag)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || (_drag->keyIndex + 1 >= std::ssize(keys)))
   {
      _drag.reset();
      return;
   }
   const ChannelKey& from = keys[_drag->keyIndex];
   const ChannelKey& to = keys[_drag->keyIndex + 1];
   const double x = (view.frameAt(mouse.x) - from.frame) / (to.frame - from.frame);
   const double change = to.value - from.value;
   const double y = (range.valueAt(view, mouse.y) - from.value) / change;
   moveHandle(*segmentCurve(timelines, _activeChannel, _drag->keyIndex), _drag->handle, x, y);
   editor.documentChanged();
   ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

void CurvePanel::handleViewMouse(Editor& editor, const Animation& a, const GraphView& view, bool hovered)
{
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 mouse = ImGui::GetMousePos();
   const int mouseFrame = std::clamp(static_cast<int>(std::lround(view.frameAt(mouse.x))), 0, a.frameCount - 1);
   if (hovered && !_drag && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      _isScrubbing = true;
   }
   if (_isScrubbing)
   {
      editor.setFrame(mouseFrame);
      _isScrubbing = ImGui::IsMouseDown(ImGuiMouseButton_Left);
   }
   if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
   {
      const std::vector<ChannelKey> keys = channelKeys(a.bones.at(editor.selectedBone()), _activeChannel);
      const auto key = std::ranges::find(keys, mouseFrame, &ChannelKey::frame);
      if ((key != keys.end()) && (key + 1 != keys.end()))
      {
         _menuKeyIndex = static_cast<int>(key - keys.begin());
         editor.setFrame(mouseFrame);
         ImGui::OpenPopup("segment menu");
      }
   }
   if (!hovered)
   {
      return;
   }
   double first = view.firstFrame;
   double span = view.frameSpan;
   if (io.KeyCtrl && (io.MouseWheel != 0))
   {
      const double anchor = view.frameAt(mouse.x);
      span = std::clamp(span * std::pow(zoomStep, -io.MouseWheel), minimumFrameSpan, static_cast<double>(a.frameCount) * 4);
      first = anchor - (anchor - first) * span / view.frameSpan;
   }
   else if (io.KeyShift && (io.MouseWheel != 0))
   {
      first -= io.MouseWheel * span / gridLabelEvery;
   }
   if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
   {
      first -= io.MouseDelta.x / (view.max.x - view.min.x) * span;
   }
   if ((first != view.firstFrame) || (span != view.frameSpan))
   {
      _firstFrame = first;
      _frameSpan = span;
   }
}

void CurvePanel::drawSegmentMenu(Editor& editor, BoneTimelines& timelines)
{
   if (!ImGui::BeginPopup("segment menu"))
   {
      return;
   }
   ImGui::TextDisabled("%s: easing from frame %d", curveChannelLabel(_activeChannel), editor.frame());
   for (const EasingPreset& preset : easingPresets())
   {
      if (ImGui::MenuItem(preset.label))
      {
         Curve* curve = segmentCurve(timelines, _activeChannel, _menuKeyIndex);
         const Curve chosen = preset.curve;
         editor.edit("set easing", [&] { *curve = chosen; });
      }
   }
   ImGui::EndPopup();
}
