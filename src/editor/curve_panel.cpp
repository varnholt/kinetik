#include "editor/curve_panel.h"

#include <cmath>
#include <cstdio>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float channelListWidth = 170.0f;
constexpr float graphPadding = 14.0f;  // air above and below the curves, and left of frame 0
constexpr int samplesPerFrame = 8;
constexpr float keyRadius = 4.0f;
constexpr float handleRadius = 3.5f;
constexpr float handleGrabRadius = 7.0f;
constexpr float curvePickDistance = 6.0f;  // how close a click must be to a curve to pick it
constexpr float curveThickness = 2.0f;
constexpr float dimCurveAlpha = 0.35f;       // the other channels of the bone being edited
constexpr float otherBoneCurveAlpha = 0.2f;  // channels of pinned bones
constexpr float hoveredCurveAlpha = 0.75f;
constexpr double zoomStep = 1.15;
constexpr double minimumFrameSpan = 2.0;
constexpr double minimumValueShare = 0.01;  // the deepest vertical zoom, as a share of the fitted values
constexpr double maximumValueShare = 50.0;
constexpr double flatRangeMargin = 1.0;  // value units around values that do not move
constexpr double rangeMarginShare = 0.08;
constexpr int gridLabelEvery = 5;
constexpr const char* channelLabelIndent = "     ";  // room for the colour dot

const ImVec4& channelColor(CurveChannel channel)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
         return theme::colors().accent;
      case CurveChannel::TranslateX:
         return theme::colors().danger;
      case CurveChannel::TranslateY:
         return theme::colors().success;
      case CurveChannel::ScaleX:
         return theme::colors().warning;
      case CurveChannel::ScaleY:
         return theme::colors().text;
      case CurveChannel::ShearX:
         return theme::colors().key;
      case CurveChannel::ShearY:
         return theme::colors().textDim;
   }
   return theme::colors().text;
}

CurvePanel::ValueUnit unitOf(CurveChannel channel)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
      case CurveChannel::ShearX:
      case CurveChannel::ShearY:
         return CurvePanel::ValueUnit::Degrees;
      case CurveChannel::TranslateX:
      case CurveChannel::TranslateY:
         return CurvePanel::ValueUnit::Pixels;
      case CurveChannel::ScaleX:
      case CurveChannel::ScaleY:
         break;
   }
   return CurvePanel::ValueUnit::Factor;
}

// The value a channel rests at when nothing moves it: a faint line marks it.
double restValue(CurvePanel::ValueUnit unit)
{
   return (unit == CurvePanel::ValueUnit::Factor) ? 1.0 : 0.0;
}

// Spreads `range` so it holds `value`.
void include(CurvePanel::ValueRange& range, double value)
{
   range.low = std::min(range.low, value);
   range.high = std::max(range.high, value);
}

// The values the channel passes through, its keys and its handles.
CurvePanel::ValueRange channelExtent(const BoneTimelines& timelines, CurveChannel channel, int lastFrame)
{
   const double first = channelValueAt(timelines, channel, 0);
   CurvePanel::ValueRange range{first, first};
   for (int s = 0; s <= lastFrame * samplesPerFrame; ++s)
   {
      include(range, channelValueAt(timelines, channel, static_cast<double>(s) / samplesPerFrame));
   }
   const std::vector<ChannelKey> keys = channelKeys(timelines, channel);
   for (size_t i = 0; i + 1 < keys.size(); ++i)
   {
      if (keys[i].curve.type != CurveType::Stepped)
      {
         include(range, handlePoint(keys[i], keys[i + 1], Handle::Out).value);
         include(range, handlePoint(keys[i], keys[i + 1], Handle::In).value);
      }
   }
   return range;
}

// The segment of `keys` that contains `frame`, or -1.
int segmentAt(const std::vector<ChannelKey>& keys, double frame)
{
   for (int i = 0; i + 1 < std::ssize(keys); ++i)
   {
      if ((frame >= keys[i].frame) && (frame < keys[i + 1].frame))
      {
         return i;
      }
   }
   return -1;
}

std::string formatValue(double value)
{
   char text[32];
   std::snprintf(text, sizeof(text), "%.2f", value);
   return text;
}

// A number next to the mouse while dragging: how high the handle is, or how far the curve bent.
void drawReadout(const std::string& text)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 at{ImGui::GetMousePos().x + theme::px(14), ImGui::GetMousePos().y - theme::px(18)};
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const float pad = theme::px(3);
   draw->AddRectFilled(
      {at.x - pad, at.y - pad}, {at.x + size.x + pad, at.y + size.y + pad}, theme::color(theme::colors().raisedBackground), pad
   );
   draw->AddText(at, theme::color(theme::colors().text), text.c_str());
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

float CurvePanel::GraphView::plotHeight() const
{
   return std::max(1.0f, max.y - min.y - theme::px(graphPadding) * 2);
}

float CurvePanel::ValueRange::y(const GraphView& view, double value) const
{
   return view.max.y - theme::px(graphPadding) - static_cast<float>((value - low) / (high - low)) * view.plotHeight();
}

double CurvePanel::ValueRange::valueAt(const GraphView& view, float screenY) const
{
   return low + (view.max.y - theme::px(graphPadding) - screenY) / view.plotHeight() * (high - low);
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
   updateShownBones(editor, *a);
   if (_bones.empty())
   {
      ui::emptyState(ICON_FA_CHART_LINE, "No keyed bone selected", "Select a bone with keys to see how its values move over time.");
      return;
   }
   if (_activeBone >= 0)
   {
      const std::vector<CurveChannel> channels = keyedChannels(a->bones.at(_activeBone));
      if (std::ranges::find(channels, _activeChannel) == channels.end())
      {
         _activeChannel = channels.front();
      }
   }
   drawToolbar(*a);
   drawChannelList(editor, *a);
   ImGui::SameLine();
   drawGraph(editor, *a);
}

void CurvePanel::updateShownBones(const Editor& editor, const Animation& a)
{
   const auto isKeyed = [&a](int bone) { return a.bones.contains(bone); };
   _activeBone = isKeyed(editor.selectedBone()) ? editor.selectedBone() : -1;
   _bones.clear();
   if (_activeBone >= 0)
   {
      _bones.push_back(_activeBone);
   }
   for (int bone : _pinnedBones)
   {
      if (isKeyed(bone) && (bone != _activeBone))
      {
         _bones.push_back(bone);
      }
   }
}

bool CurvePanel::isFramingAll() const
{
   return (_frameSpan <= 0) && (_valueLow == 0.0) && (_valueHigh == 1.0);
}

void CurvePanel::frameAll()
{
   _frameSpan = 0;
   _valueLow = 0;
   _valueHigh = 1;
}

void CurvePanel::drawToolbar(const Animation& a)
{
   if (ui::toggleButton(ICON_FA_EXPAND, isFramingAll(), "Frame all: fit every frame and every value"))
   {
      frameAll();
   }
   ImGui::SameLine();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ui::iconButton(
      ICON_FA_CIRCLE_QUESTION,
      "Each line is one value of a bone over time.\n"
      "Click a key to show its handles; drag a handle to shape the motion.\n"
      "Drag the curve itself to bend it: between two equal keys that makes a bump.\n"
      "Right-click a key for an easing preset.\n"
      "Click a curve or a channel name to edit it; pin a bone to keep it in the Graph.\n"
      "Y of move, scale and shear follows X's easing until you unlink it with the chain button.\n"
      "Ctrl+wheel zooms the frames, Alt+wheel the values; Shift+wheel or the middle mouse button pans."
   );
   ImGui::PopStyleColor();
   ImGui::SameLine();
   ImGui::AlignTextToFramePadding();
   ImGui::TextColored(theme::colors().textFaint, "%s, %d frames", a.name.c_str(), a.frameCount);
}

void CurvePanel::drawChannelList(Editor& editor, Animation& a)
{
   ImGui::BeginChild("channels", {theme::px(channelListWidth), 0});
   for (int bone : _bones)
   {
      ImGui::PushID(bone);
      drawBoneHeader(editor, bone);
      BoneTimelines& timelines = a.bones.at(bone);
      for (CurveChannel channel : keyedChannels(timelines))
      {
         ImGui::PushID(static_cast<int>(channel));
         const bool isActive = (bone == _activeBone) && (channel == _activeChannel);
         const bool hasLinkButton =
            (channel == CurveChannel::TranslateY) || (channel == CurveChannel::ScaleY) || (channel == CurveChannel::ShearY);
         const float buttonWidth = hasLinkButton ? ImGui::GetFrameHeight() : 0.0f;
         ImGui::PushStyleColor(ImGuiCol_Text, isActive ? theme::colors().text : theme::colors().textDim);
         const std::string label = std::string(channelLabelIndent) + curveChannelLabel(channel);
         if (ImGui::Selectable(label.c_str(), isActive, ImGuiSelectableFlags_None, {ImGui::GetContentRegionAvail().x - buttonWidth, 0}))
         {
            editor.selectBone(bone);
            _activeChannel = channel;
         }
         ImGui::PopStyleColor();
         // The dot in the channel's colour.
         const ImVec2 itemMin = ImGui::GetItemRectMin();
         const float dot = ImGui::GetFontSize() * 0.3f;
         ImGui::GetWindowDrawList()->AddCircleFilled(
            {itemMin.x + ImGui::GetFontSize() * 0.6f, itemMin.y + ImGui::GetTextLineHeight() * 0.5f},
            dot,
            theme::color(channelColor(channel), (bone == _activeBone) ? 1.0f : dimCurveAlpha)
         );
         if (hasLinkButton)
         {
            ImGui::SameLine(0, 0);
            drawLinkButton(editor, timelines, channel);
         }
         ImGui::PopID();
      }
      ImGui::PopID();
   }
   ImGui::EndChild();
}

void CurvePanel::drawBoneHeader(Editor& editor, int bone)
{
   const bool isPinned = std::ranges::find(_pinnedBones, bone) != _pinnedBones.end();
   ImGui::AlignTextToFramePadding();
   ImGui::TextColored((bone == _activeBone) ? theme::colors().text : theme::colors().textDim, "%s", editor.rig().bones[bone].name.c_str());
   ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
   const char* tip = isPinned ? "Pinned: stays in the Graph while other bones are selected. Click to unpin."
                              : "Pin: keep this bone's curves in the Graph while you select other bones";
   if (ui::toggleButton(ICON_FA_THUMBTACK, isPinned, tip))
   {
      if (isPinned)
      {
         std::erase(_pinnedBones, bone);
      }
      else
      {
         _pinnedBones.push_back(bone);
      }
   }
}

void CurvePanel::drawLinkButton(Editor& editor, BoneTimelines& timelines, CurveChannel channel)
{
   const bool isLinked = areAxesLinked(timelines, channel);
   const char* tip = isLinked ? "Y follows X's easing. Click to shape Y on its own."
                              : "Y has its own easing. Click to make it follow X again (Y's own shapes are dropped).";
   ImGui::PushStyleColor(ImGuiCol_Text, isLinked ? theme::colors().textFaint : theme::colors().accent);
   if (ui::iconButton(isLinked ? ICON_FA_LINK : ICON_FA_LINK_SLASH, tip))
   {
      editor.edit(isLinked ? "unlink x and y easing" : "link x and y easing", [&] { setAxesLinked(timelines, channel, !isLinked); });
   }
   ImGui::PopStyleColor();
}

CurvePanel::Ranges CurvePanel::fittedRanges(const Animation& a) const
{
   Ranges ranges;
   for (int bone : _bones)
   {
      const BoneTimelines& timelines = a.bones.at(bone);
      for (CurveChannel channel : keyedChannels(timelines))
      {
         const ValueRange extent = channelExtent(timelines, channel, a.frameCount);
         const auto [it, isNew] = ranges.try_emplace(unitOf(channel), extent);
         include(it->second, extent.low);
         include(it->second, extent.high);
      }
   }
   for (auto& [unit, range] : ranges)
   {
      const double margin = (range.high - range.low > 0) ? (range.high - range.low) * rangeMarginShare : flatRangeMargin;
      range = {range.low - margin, range.high + margin};
   }
   return ranges;
}

CurvePanel::ValueRange CurvePanel::zoomed(const ValueRange& fitted) const
{
   const double span = fitted.high - fitted.low;
   return {fitted.low + span * _valueLow, fitted.low + span * _valueHigh};
}

bool CurvePanel::isDragging() const
{
   return !std::holds_alternative<std::monostate>(_drag);
}

std::optional<CurvePanel::CurveId> CurvePanel::curveNear(const Animation& a, const GraphView& view, const Ranges& ranges) const
{
   const ImVec2 mouse = ImGui::GetMousePos();
   const double frame = std::clamp(view.frameAt(mouse.x), 0.0, static_cast<double>(a.frameCount));
   std::optional<CurveId> nearest;
   float nearestDistance = theme::px(curvePickDistance);
   for (int bone : _bones)
   {
      const BoneTimelines& timelines = a.bones.at(bone);
      for (CurveChannel channel : keyedChannels(timelines))
      {
         const float y = ranges.at(unitOf(channel)).y(view, channelValueAt(timelines, channel, frame));
         const float distance = std::abs(y - mouse.y);
         // The curve being edited wins a tie, so overlapping lines stay easy to bend.
         const bool isActive = (bone == _activeBone) && (channel == _activeChannel);
         if ((distance < nearestDistance) || (isActive && (distance <= nearestDistance)))
         {
            nearest = CurveId{bone, channel};
            nearestDistance = distance;
         }
      }
   }
   return nearest;
}

void CurvePanel::drawGraph(Editor& editor, Animation& a)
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
   const bool isHovered = ImGui::IsItemHovered();

   if (!isDragging())
   {
      _fittedRanges = fittedRanges(a);
   }
   Ranges ranges;
   for (const auto& [unit, fitted] : _fittedRanges)
   {
      ranges[unit] = zoomed(fitted);
   }
   const std::optional<CurveId> hoveredCurve = (isHovered && !isDragging()) ? curveNear(a, view, ranges) : std::nullopt;
   const CurveId active{_activeBone, _activeChannel};

   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(view.min, view.max, true);
   drawGrid(editor, a, view);
   for (int bone : _bones)
   {
      const BoneTimelines& timelines = a.bones.at(bone);
      for (CurveChannel channel : keyedChannels(timelines))
      {
         const CurveId id{bone, channel};
         if (id == active)
         {
            continue;
         }
         const float alpha = (id == hoveredCurve) ? hoveredCurveAlpha : ((bone == _activeBone) ? dimCurveAlpha : otherBoneCurveAlpha);
         drawCurve(timelines, channel, view, ranges.at(unitOf(channel)), alpha);
      }
   }
   if (_activeBone >= 0)
   {
      BoneTimelines& timelines = a.bones.at(_activeBone);
      const ValueRange& range = ranges.at(unitOf(_activeChannel));
      drawValueLabels(view, range);
      for (CurveChannel channel : keyedChannels(timelines))
      {
         if (channel != _activeChannel)
         {
            drawKeys(timelines, channel, view, ranges.at(unitOf(channel)), false);
         }
      }
      drawCurve(timelines, _activeChannel, view, range, 1.0f);
      drawKeys(timelines, _activeChannel, view, range, true);
      drawHandles(editor, timelines, view, range, isHovered);
      dragBendToMouse(editor, timelines, view, range);
   }
   draw->PopClipRect();

   if (hoveredCurve && !(*hoveredCurve == active))
   {
      ui::tooltip(
         (editor.rig().bones[hoveredCurve->bone].name + ": " + curveChannelLabel(hoveredCurve->channel) + "\nClick to edit").c_str()
      );
   }
   else if (hoveredCurve)
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
   }
   handleGraphClick(editor, a, view, ranges, isHovered);
   handleViewMouse(editor, a, view, isHovered);
   if (_activeBone >= 0)
   {
      drawSegmentMenu(editor, a.bones.at(_activeBone));
   }
}

void CurvePanel::drawGrid(Editor& editor, const Animation& a, const GraphView& view) const
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(view.min, view.max, theme::color(theme::colors().appBackground));
   for (int f = 0; f <= a.frameCount; ++f)
   {
      const float x = view.x(f);
      const bool isLabeled = (f % gridLabelEvery) == 0;
      draw->AddLine({x, view.min.y}, {x, view.max.y}, theme::color(theme::colors().contrast, isLabeled ? 0.055f : 0.024f));
      if (isLabeled || (f == a.frameCount))
      {
         draw->AddText({x + theme::px(3), view.min.y + theme::px(2)}, theme::color(theme::colors().textFaint), std::to_string(f).c_str());
      }
   }
   // The loop end is never shown: the cycle blends into it.
   draw->AddRectFilled({view.x(a.frameCount), view.min.y}, view.max, theme::color(theme::colors().shadow, 0.235f));
   const float frameX = view.x(editor.frame());
   draw->AddLine({frameX, view.min.y}, {frameX, view.max.y}, theme::color(theme::colors().accent, 0.8f), 1.5f);
}

// The edited channel's rest line, and the values at the right edge near the top (below the
// frame numbers) and at the bottom.
void CurvePanel::drawValueLabels(const GraphView& view, const ValueRange& range) const
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float restY = range.y(view, restValue(unitOf(_activeChannel)));
   draw->AddLine({view.min.x, restY}, {view.max.x, restY}, theme::color(theme::colors().contrast, 0.07f));
   const float right = view.max.x - theme::px(4);
   const float lineHeight = ImGui::GetTextLineHeight();
   for (const float centerY : {view.min.y + lineHeight * 1.5f, view.max.y - lineHeight})
   {
      const std::string text = formatValue(range.valueAt(view, centerY));
      draw->AddText(
         {right - ImGui::CalcTextSize(text.c_str()).x, centerY - lineHeight * 0.5f}, theme::color(theme::colors().textFaint), text.c_str()
      );
   }
}

void CurvePanel::drawCurve(
   const BoneTimelines& timelines,
   CurveChannel channel,
   const GraphView& view,
   const ValueRange& range,
   float alpha
) const
{
   const int first = static_cast<int>(std::floor(std::max(view.firstFrame, 0.0)));
   const int last = static_cast<int>(std::ceil(view.firstFrame + view.frameSpan));
   std::vector<ImVec2> points;
   for (int s = first * samplesPerFrame; s <= last * samplesPerFrame; ++s)
   {
      const double frame = static_cast<double>(s) / samplesPerFrame;
      points.push_back({view.x(frame), range.y(view, channelValueAt(timelines, channel, frame))});
   }
   ImGui::GetWindowDrawList()->AddPolyline(
      points.data(),
      static_cast<int>(points.size()),
      theme::color(channelColor(channel), alpha),
      ImDrawFlags_None,
      theme::px(curveThickness)
   );
}

void CurvePanel::drawKeys(
   const BoneTimelines& timelines,
   CurveChannel channel,
   const GraphView& view,
   const ValueRange& range,
   bool isActive
) const
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImU32 color = isActive ? theme::color(theme::colors().key) : theme::color(channelColor(channel), dimCurveAlpha);
   for (const ChannelKey& key : channelKeys(timelines, channel))
   {
      const ImVec2 c{view.x(key.frame), range.y(view, key.value)};
      draw->AddCircleFilled(c, theme::px(keyRadius) + 1, theme::color(theme::colors().shadow, 0.63f));
      draw->AddCircleFilled(c, theme::px(keyRadius), color);
   }
}

void CurvePanel::drawHandles(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range, bool isHovered)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const std::vector<ChannelKey> keys = channelKeys(timelines, _activeChannel);
   const ImVec2 mouse = ImGui::GetMousePos();
   const float grab = theme::px(handleGrabRadius);
   const bool canGrab = isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !isDragging();
   const HandleDrag* dragged = std::get_if<HandleDrag>(&_drag);
   for (int i = 0; i + 1 < std::ssize(keys); ++i)
   {
      // A held value has no shape to drag.
      if (keys[i].curve.type == CurveType::Stepped)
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
         const GraphPoint target = handlePoint(keys[i], keys[i + 1], h);
         const ImVec2 p{view.x(target.frame), range.y(view, target.value)};
         const ImVec2 a{view.x(anchor.frame), range.y(view, anchor.value)};
         const bool isNear = (std::abs(mouse.x - p.x) <= grab) && (std::abs(mouse.y - p.y) <= grab);
         const bool isDragged = (dragged != nullptr) && (dragged->keyIndex == i) && (dragged->handle == h);
         const ImU32 color = theme::color((isNear || isDragged) ? theme::colors().accentHovered : theme::colors().textDim);
         draw->AddLine(a, p, color);
         draw->AddCircleFilled(p, theme::px(handleRadius), color);
         if (canGrab && isNear)
         {
            editor.beginEdit("shape curve");
            _drag = HandleDrag{i, h};
         }
      }
   }
   dragHandleToMouse(editor, timelines, view, range);
}

void CurvePanel::dragHandleToMouse(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range)
{
   const HandleDrag* drag = std::get_if<HandleDrag>(&_drag);
   if (drag == nullptr)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      _drag = std::monostate{};
      return;
   }
   const ImVec2 mouse = ImGui::GetMousePos();
   const GraphPoint target{view.frameAt(mouse.x), range.valueAt(view, mouse.y)};
   dragHandle(timelines, _activeChannel, drag->keyIndex, drag->handle, target);
   editor.documentChanged();
   ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
   drawReadout(formatValue(target.value));
}

bool CurvePanel::startBend(const BoneTimelines& timelines, double frame, double value)
{
   const std::vector<ChannelKey> keys = channelKeys(timelines, _activeChannel);
   const int segment = segmentAt(keys, frame);
   if ((segment < 0) || (keys[segment].curve.type == CurveType::Stepped))
   {
      return false;
   }
   const ChannelKey& from = keys[segment];
   const double grabTime = (frame - from.frame) / (keys[segment + 1].frame - from.frame);
   _drag = BendDrag{segment, from.curve, grabTime, frame, value, false};
   return true;
}

void CurvePanel::dragBendToMouse(Editor& editor, BoneTimelines& timelines, const GraphView& view, const ValueRange& range)
{
   BendDrag* bend = std::get_if<BendDrag>(&_drag);
   if (bend == nullptr)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      if (!bend->hasStarted)
      {
         // A click on the curve without pulling it goes to that frame, like a click beside it.
         editor.setFrame(static_cast<int>(std::lround(bend->grabFrame)));
      }
      _drag = std::monostate{};
      return;
   }
   if (!bend->hasStarted && !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
   {
      return;
   }
   if (!bend->hasStarted)
   {
      editor.beginEdit("bend curve");
      bend->hasStarted = true;
   }
   const double raise = range.valueAt(view, ImGui::GetMousePos().y) - bend->grabValue;
   bendSegment(timelines, _activeChannel, bend->keyIndex, bend->original, bend->grabTime, raise);
   editor.documentChanged();
   ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
   drawReadout(((raise >= 0) ? "+" : "") + formatValue(raise));
}

void CurvePanel::handleGraphClick(Editor& editor, Animation& a, const GraphView& view, const Ranges& ranges, bool isHovered)
{
   if (!isHovered || isDragging() || !ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      return;
   }
   if (const std::optional<CurveId> picked = curveNear(a, view, ranges))
   {
      if ((picked->bone != _activeBone) || (picked->channel != _activeChannel))
      {
         editor.selectBone(picked->bone);
         _activeChannel = picked->channel;
         return;
      }
      const ImVec2 mouse = ImGui::GetMousePos();
      const double value = ranges.at(unitOf(_activeChannel)).valueAt(view, mouse.y);
      if (startBend(a.bones.at(_activeBone), view.frameAt(mouse.x), value))
      {
         return;
      }
   }
   _isScrubbing = true;
}

void CurvePanel::handleViewMouse(Editor& editor, const Animation& a, const GraphView& view, bool isHovered)
{
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 mouse = ImGui::GetMousePos();
   const int mouseFrame = std::clamp(static_cast<int>(std::lround(view.frameAt(mouse.x))), 0, a.frameCount - 1);
   if (_isScrubbing)
   {
      editor.setFrame(mouseFrame);
      _isScrubbing = ImGui::IsMouseDown(ImGuiMouseButton_Left);
   }
   if (isHovered && (_activeBone >= 0) && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
   {
      const std::vector<ChannelKey> keys = channelKeys(a.bones.at(_activeBone), _activeChannel);
      const auto key = std::ranges::find(keys, mouseFrame, &ChannelKey::frame);
      if ((key != keys.end()) && (key + 1 != keys.end()))
      {
         _menuKeyIndex = static_cast<int>(key - keys.begin());
         editor.setFrame(mouseFrame);
         ImGui::OpenPopup("segment menu");
      }
   }
   if (!isHovered)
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
   else if (io.KeyAlt && (io.MouseWheel != 0))
   {
      // Zooms the values around the one under the mouse.
      const double share = _valueHigh - _valueLow;
      const double anchor = _valueLow + (view.max.y - theme::px(graphPadding) - mouse.y) / view.plotHeight() * share;
      const double zoomedShare = std::clamp(share * std::pow(zoomStep, -io.MouseWheel), minimumValueShare, maximumValueShare);
      _valueLow = anchor - (anchor - _valueLow) * zoomedShare / share;
      _valueHigh = _valueLow + zoomedShare;
   }
   if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
   {
      first -= io.MouseDelta.x / (view.max.x - view.min.x) * span;
      const double shift = io.MouseDelta.y / view.plotHeight() * (_valueHigh - _valueLow);
      _valueLow += shift;
      _valueHigh += shift;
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
         const Curve chosen = preset.curve;
         const int keyIndex = _menuKeyIndex;
         const CurveChannel channel = _activeChannel;
         editor.edit("set easing", [&] { setSegmentEasing(timelines, channel, keyIndex, chosen); });
      }
   }
   ImGui::EndPopup();
}
