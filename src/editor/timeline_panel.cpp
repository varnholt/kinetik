#include "editor/timeline_panel.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "core/cycle_tools.h"
#include "core/path_attachments.h"
#include "editor/act_out_panel.h"
#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/sound_controls.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "exporters/exporter_registry.h"

namespace
{
constexpr float labelWidth = 150.0f;
constexpr float rulerHeight = 20.0f;
constexpr float guideMarkInset = 6.0f;  // keeps the outline of the frames inside the sheet
constexpr float rowHeight = 22.0f;
constexpr float minimumThumbHeight = 28.0f;
constexpr float maximumThumbHeight = 64.0f;
constexpr float minimumThumbAspect = 0.1f;  // keeps a very tall figure from a zero-width thumbnail
constexpr float minimumCellWidth = 18.0f;
constexpr float maximumCellWidth = 96.0f;
constexpr float fittedCellMaximum = 56.0f;
constexpr float cellZoomStep = 1.15f;
constexpr float keySize = 5.0f;
constexpr float minimumLabeledCell = 22.0f;
constexpr int rulerLabelEvery = 5;
constexpr float waveformStep = 2.0f;  // one bar and the gap after it
constexpr float waveformOpacity = 0.55f;
constexpr float playbackSpeedMinimum = 0.1f;
constexpr float playbackSpeedMaximum = 2.0f;
constexpr float keyOutlineAlpha = 0.63f;

constexpr float labelPadding = 8.0f;
constexpr float marqueeRounding = 2.0f;
constexpr float channelIndent = 1.5f;  // in font heights, under the bone's icon

template <typename Value>
void appendKeys(KeyRow& row, Channel channel, int target, const Keys<Value>& keys)
{
   for (const auto& k : keys)
   {
      row.keys.push_back({channel, target, k.frame});
   }
}

template <typename Value>
void appendChannelRow(std::vector<KeyRow>& rows, const char* label, Channel channel, int bone, const Keys<Value>& keys)
{
   if (keys.empty())
   {
      return;
   }
   KeyRow row{label, {}, RowKind::BoneChannel, bone};
   appendKeys(row, channel, bone, keys);
   rows.push_back(row);
}

// The name of a physics constraint's key row: the bone that sways.
std::string physicsRowLabel(const Rig& rig, int constraint)
{
   if (constraint == allPhysicsConstraints)
   {
      return "Sway (all)";
   }
   const PhysicsConstraintData& data = rig.physicsConstraints[constraint];
   return ((data.bone >= 0) ? rig.bones[data.bone].name : data.name) + " sway";
}

// The rows of the sheet: all keys, the events a game gets, then one row per bone (with a row
// per channel when it is expanded), slot, IK and path constraint and slot colour, and the draw order.
std::vector<KeyRow> buildRows(const Rig& rig, const Animation& a, const std::set<int>& expandedBones)
{
   std::vector<KeyRow> rows;
   rows.push_back({"All keys", allKeys(a), RowKind::Summary});
   for (const auto& [event, keys] : a.events)
   {
      KeyRow row{rig.events[event].name, {}, RowKind::Event, event};
      appendKeys(row, Channel::Event, event, keys);
      rows.push_back(row);
   }
   for (const auto& [bone, t] : a.bones)
   {
      KeyRow row{rig.bones[bone].name, {}, RowKind::Bone, bone, expandedBones.contains(bone)};
      appendKeys(row, Channel::Rotate, bone, t.rotate);
      appendKeys(row, Channel::Translate, bone, t.translate);
      appendKeys(row, Channel::Scale, bone, t.scale);
      appendKeys(row, Channel::Shear, bone, t.shear);
      rows.push_back(row);
      if (row.isExpanded)
      {
         appendChannelRow(rows, "rotate", Channel::Rotate, bone, t.rotate);
         appendChannelRow(rows, "translate", Channel::Translate, bone, t.translate);
         appendChannelRow(rows, "scale", Channel::Scale, bone, t.scale);
         if (!t.shear.empty())
         {
            appendChannelRow(rows, "shear", Channel::Shear, bone, t.shear);
         }
      }
   }
   for (const auto& [slot, keys] : a.attachments)
   {
      KeyRow row{rig.slots[slot].name, {}, RowKind::Slot, slot};
      appendKeys(row, Channel::Attachment, slot, keys);
      rows.push_back(row);
   }
   for (const auto& [constraint, keys] : a.ik)
   {
      KeyRow row{rig.ikConstraints[constraint].name, {}, RowKind::Ik, constraint};
      appendKeys(row, Channel::Ik, constraint, keys);
      rows.push_back(row);
   }
   for (const auto& [constraint, t] : a.paths)
   {
      KeyRow row{rig.pathConstraints[constraint].name, {}, RowKind::Path, constraint};
      appendKeys(row, Channel::PathPosition, constraint, t.position);
      appendKeys(row, Channel::PathSpacing, constraint, t.spacing);
      appendKeys(row, Channel::PathMix, constraint, t.mix);
      rows.push_back(row);
   }
   for (const auto& [slider, t] : a.sliders)
   {
      KeyRow row{rig.sliders[slider].name, {}, RowKind::Slider, slider};
      appendKeys(row, Channel::SliderFrame, slider, t.frame);
      appendKeys(row, Channel::SliderMix, slider, t.mix);
      rows.push_back(row);
   }
   for (const auto& [constraint, keys] : a.transforms)
   {
      KeyRow row{rig.transformConstraints[constraint].name, {}, RowKind::Transform, constraint};
      appendKeys(row, Channel::TransformMix, constraint, keys);
      rows.push_back(row);
   }
   for (const auto& [constraint, t] : a.physics)
   {
      KeyRow row{physicsRowLabel(rig, constraint), {}, RowKind::Physics, constraint};
      for (size_t p = 0; p < physicsProperties.size(); ++p)
      {
         appendKeys(row, physicsChannel(p), constraint, t.*(physicsProperties[p].keys));
      }
      appendKeys(row, Channel::PhysicsReset, constraint, t.resets);
      rows.push_back(row);
   }
   for (const auto& [slot, keys] : a.colors)
   {
      KeyRow row{rig.slots[slot].name + " colour", {}, RowKind::Color, slot};
      appendKeys(row, Channel::Color, slot, keys);
      rows.push_back(row);
   }
   for (const auto& [slot, keys] : a.darkColors)
   {
      KeyRow row{rig.slots[slot].name + " tint black", {}, RowKind::Color, slot};
      appendKeys(row, Channel::DarkColor, slot, keys);
      rows.push_back(row);
   }
   if (!a.drawOrder.empty())
   {
      KeyRow row{"Draw order", {}, RowKind::DrawOrder, 0};
      appendKeys(row, Channel::DrawOrder, 0, a.drawOrder);
      rows.push_back(row);
   }
   for (const auto& [target, keys] : a.deforms)
   {
      if (!rows.empty() && (rows.back().kind == RowKind::Deform) && (rows.back().index == target.slot))
      {
         appendKeys(rows.back(), Channel::Deform, target.slot, keys);  // another mesh of the same slot
         continue;
      }
      const char* shape = (deformedPath(rig, target) != nullptr) ? " path" : " mesh";
      KeyRow row{rig.slots[target.slot].name + shape, {}, RowKind::Deform, target.slot};
      appendKeys(row, Channel::Deform, target.slot, keys);
      rows.push_back(row);
   }
   for (const auto& [target, keys] : a.sequences)
   {
      if (!rows.empty() && (rows.back().kind == RowKind::Sequence) && (rows.back().index == target.slot))
      {
         appendKeys(rows.back(), Channel::Sequence, target.slot, keys);  // another sequence of the same slot
         continue;
      }
      KeyRow row{rig.slots[target.slot].name + " images", {}, RowKind::Sequence, target.slot};
      appendKeys(row, Channel::Sequence, target.slot, keys);
      rows.push_back(row);
   }
   return rows;
}

const char* rowIcon(RowKind kind)
{
   switch (kind)
   {
      case RowKind::Summary:
         return ICON_FA_DIAMOND;
      case RowKind::Bone:
         return ICON_FA_BONE;
      case RowKind::BoneChannel:
         return "";
      case RowKind::Slot:
         return ICON_FA_IMAGE;
      case RowKind::Ik:
         return ICON_FA_LINK;
      case RowKind::Path:
         return ICON_FA_BEZIER_CURVE;
      case RowKind::Slider:
         return ICON_FA_SLIDERS;
      case RowKind::Transform:
         return ICON_FA_CLONE;
      case RowKind::Physics:
         return ICON_FA_WIND;
      case RowKind::Color:
         return ICON_FA_PALETTE;
      case RowKind::DrawOrder:
         return ICON_FA_LAYER_GROUP;
      case RowKind::Event:
         return ICON_FA_FLAG;
      case RowKind::Deform:
         return ICON_FA_DRAW_POLYGON;
      case RowKind::Sequence:
         return ICON_FA_FILM;
   }
   return "";
}

void drawDiamond(ImDrawList* draw, ImVec2 c, float r, ImU32 color, ImU32 outline = theme::color(theme::colors().shadow, keyOutlineAlpha))
{
   draw->AddQuadFilled({c.x, c.y - r - 1}, {c.x + r + 1, c.y}, {c.x, c.y + r + 1}, {c.x - r - 1, c.y}, outline);
   draw->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, color);
}

// Faint diagonal lines that mark the loop-end column as "not a real frame".
void drawHatching(ImDrawList* draw, ImVec2 min, ImVec2 max)
{
   const float step = theme::px(6);
   draw->PushClipRect(min, max, true);
   for (float x = min.x - (max.y - min.y); x < max.x; x += step)
   {
      draw->AddLine({x, max.y}, {x + (max.y - min.y), min.y}, theme::color(theme::colors().contrast, 0.04f));
   }
   draw->PopClipRect();
}

void commandMenuItem(Editor& editor, const char* label, const char* commandName)
{
   const Command* c = editor.findCommand(commandName);
   if (ImGui::MenuItem(label, c->shortcutLabel.c_str(), false, c->isEnabled()))
   {
      c->run();
   }
}

void commandButton(Editor& editor, const char* icon, const char* commandName, const char* tip)
{
   const Command* c = editor.findCommand(commandName);
   if (ui::iconButton(icon, tip, c->shortcutLabel.c_str(), c->isEnabled()))
   {
      c->run();
   }
}
}  // namespace

std::vector<int> KeyRow::frames() const
{
   std::vector<int> result;
   for (const KeyRef& k : keys)
   {
      result.push_back(k.frame);
   }
   std::ranges::sort(result);
   const auto duplicates = std::ranges::unique(result);
   result.erase(duplicates.begin(), duplicates.end());
   return result;
}

KeySelection KeyRow::keysOn(int frame) const
{
   KeySelection result;
   for (const KeyRef& k : keys)
   {
      if (k.frame == frame)
      {
         result.insert(k);
      }
   }
   return result;
}

void TimelinePanel::draw(Editor& editor)
{
   const bool isShown = ImGui::Begin(windowName, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   Animation* a = editor.animation();
   if (a == nullptr)
   {
      ui::emptyState(ICON_FA_FILM, "Setup pose", "Pick an animation on the left, or make a new one (Ctrl+Shift+N), to animate.");
      ImGui::End();
      return;
   }
   if (a != _selectionAnimation)
   {
      editor.selectedKeys.clear();
      _selectionAnimation = a;
   }
   editor.selectedKeys = existingKeys(*a, editor.selectedKeys);
   if (isShown)
   {
      _filmstrip.update(editor);
   }
   drawControls(editor, *a);
   drawSheet(editor, *a);
   ImGui::End();
}

void TimelinePanel::drawControls(Editor& editor, Animation& a)
{
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(2), ImGui::GetStyle().ItemSpacing.y});
   drawTransport(editor);
   ImGui::PopStyleVar();
   ui::verticalSeparator();
   drawTiming(editor, a);
   ui::verticalSeparator();
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(2), ImGui::GetStyle().ItemSpacing.y});
   drawCycleTools(editor);
   ImGui::PopStyleVar();
   drawViewControls();
}

void TimelinePanel::drawTransport(Editor& editor)
{
   commandButton(editor, ICON_FA_BACKWARD_FAST, "First frame", "First frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_BACKWARD_STEP, "Previous frame", "Previous frame");
   ImGui::SameLine();
   const bool playing = editor.isPlaying();
   if (playing)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().accentHovered);
   }
   if (ui::iconButton(playing ? ICON_FA_PAUSE : ICON_FA_PLAY, playing ? "Pause" : "Play", "Space"))
   {
      editor.togglePlay();
   }
   guide_marks::item("timeline:play");
   if (playing)
   {
      ImGui::PopStyleColor();
   }
   ImGui::SameLine();
   commandButton(editor, ICON_FA_FORWARD_STEP, "Next frame", "Next frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_FORWARD_FAST, "Last frame", "Last frame");
   ImGui::SameLine();
   ImGui::PushStyleColor(ImGuiCol_Text, editor.actOutPanel().isActive() ? theme::colors().record : theme::colors().recordSoft);
   commandButton(editor, ICON_FA_CIRCLE, actOutCommand::record, "Act it out: play and record the bones you drag");
   ImGui::PopStyleColor();
}

void TimelinePanel::drawTiming(Editor& editor, Animation& a)
{
   // The current frame, typed or dragged, out of the frame count.
   int frame = editor.frame();
   ImGui::SetNextItemWidth(ImGui::CalcTextSize("000").x + ImGui::GetStyle().FramePadding.x * 2);
   if (ImGui::DragInt("##frame", &frame, 0.2f, 0, a.frameCount - 1))
   {
      editor.setFrame(frame);
   }
   ui::tooltip("Current frame: drag, or double-click to type", ", and .");
   ImGui::SameLine(0, theme::px(4));
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::Text("/ %d", a.frameCount);
   ImGui::PopStyleColor();

   ImGui::SameLine(0, theme::px(12));
   float fps = static_cast<float>(framesPerSecond(a.frameMilliseconds));
   ImGui::SetNextItemWidth(ImGui::CalcTextSize("00.0 fps").x + ImGui::GetStyle().FramePadding.x * 2);
   if (ImGui::DragFloat("##fps", &fps, 0.1f, 1.0f, static_cast<float>(maxFramesPerSecond), "%.1f fps"))
   {
      editor.edit("frame rate", [&] { a.frameMilliseconds = frameMillisecondsAt(std::max(1.0f, fps)); });
   }
   ui::tooltip("Frame rate of this animation: drag, or double-click to type");

   ImGui::SameLine();
   ImGui::SetNextItemWidth(ImGui::CalcTextSize("0.0x").x + ImGui::GetStyle().FramePadding.x * 2);
   ImGui::DragFloat("##speed", &editor.view.playbackSpeed, 0.01f, playbackSpeedMinimum, playbackSpeedMaximum, "%.1fx");
   ui::tooltip("Playback speed in the editor only (the export keeps the frame rate)");

   ImGui::SameLine();
   static constexpr const char* loopIcons[] = {ICON_FA_REPEAT, ICON_FA_RIGHT_LEFT, ICON_FA_ARROW_RIGHT_TO_BRACKET};
   static constexpr const char* loopTips[] = {
      "Playback: loop (click for ping-pong)", "Playback: ping-pong (click for once)", "Playback: once (click for loop)"
   };
   const int loop = static_cast<int>(a.loopMode);
   if (ui::iconButton(loopIcons[loop], loopTips[loop]))
   {
      editor.edit("playback mode", [&] { a.loopMode = static_cast<LoopMode>((loop + 1) % std::ssize(loopIcons)); });
   }

   if (a.loopMode == LoopMode::Once)
   {
      ImGui::SameLine();
      bool& repeat = editor.view.repeatPlayback;
      if (ui::toggleButton(
             ICON_FA_INFINITY, repeat, repeat ? "Repeat in the editor: on (the export still plays once)" : "Repeat in the editor: off"
          ))
      {
         repeat = !repeat;
      }
   }
}

void TimelinePanel::drawCycleTools(Editor& editor)
{
   commandButton(
      editor,
      ICON_FA_CLONE,
      "Build second half from first half (mirrored)",
      "Mirror first half into second: builds a walk or run from its first step"
   );
   ImGui::SameLine();
   commandButton(editor, ICON_FA_LEFT_RIGHT, "Mirror pose (swap front and back limbs)", "Mirror this pose: swap front and back limbs");
   ImGui::SameLine();
   commandButton(
      editor, ICON_FA_ARROWS_ROTATE, "Close the loop (key frame 0 at the end)", "Close the loop: key frame 0 again at the loop end"
   );
   ImGui::SameLine();
   commandButton(
      editor,
      ICON_FA_ANGLES_LEFT,
      "Offset cycle of the selected rows a frame earlier",
      "Offset the cycle a frame earlier: every key of the selected rows moves, wrapping around the loop end.\n"
      "Select a key or click a row name first (looping animations only)."
   );
   ImGui::SameLine();
   commandButton(
      editor,
      ICON_FA_ANGLES_RIGHT,
      "Offset cycle of the selected rows a frame later",
      "Offset the cycle a frame later, e.g. to let an arm swing trail the legs: every key of the selected rows\n"
      "moves, wrapping around the loop end. Select a key or click a row name first (looping animations only)."
   );
   ImGui::SameLine();
   commandButton(editor, ICON_FA_SQUARE_PLUS, "Insert a frame here", "Insert a frame here");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_SQUARE_MINUS, "Delete this frame", "Delete this frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_ERASER, "Delete keys on this frame", "Delete the keys on this frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_FLAG, "Add event on this frame...", "Add an event on this frame: footstep, hit, spawn...");
}

void TimelinePanel::drawViewControls()
{
   constexpr int buttonCount = 4;
   const float width = (ImGui::GetFrameHeight() * buttonCount) + (ImGui::GetStyle().ItemSpacing.x * (buttonCount - 1));
   const float right = ImGui::GetContentRegionMax().x - width;
   ImGui::SameLine();
   if (ImGui::GetCursorPosX() > right)
   {
      ImGui::NewLine();
      return;
   }
   ImGui::SetCursorPosX(right);
   const bool canZoomOut = _shownCellWidth > theme::px(minimumCellWidth);
   if (ui::iconButton(ICON_FA_MAGNIFYING_GLASS_MINUS, "Zoom out: narrower frames, more of them in view", "Ctrl+wheel", canZoomOut))
   {
      zoomFrames(-1);
   }
   ImGui::SameLine();
   const bool canZoomIn = _shownCellWidth < theme::px(maximumCellWidth);
   if (ui::iconButton(ICON_FA_MAGNIFYING_GLASS_PLUS, "Zoom in: wider frames", "Ctrl+wheel", canZoomIn))
   {
      zoomFrames(1);
   }
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_ARROWS_LEFT_RIGHT_TO_LINE, _cellWidth <= 0, "Fit all frames into the width"))
   {
      _cellWidth = 0;
   }
   ImGui::SameLine();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ui::iconButton(
      ICON_FA_CIRCLE_QUESTION,
      "Click or drag on the frame strip to scrub.\n"
      "Click a key to select it; Shift or Ctrl+click adds, drag on empty space for a box.\n"
      "Click a row name to select its bone and keys; the arrow shows rotate, translate and scale.\n"
      "Double-click a frame number to select all its keys.\n"
      "Drag selected keys to move them; Alt+drag the first or last key to stretch the timing.\n"
      "In a loop, keys moved past the end come back in at the start, and the first and last pose stay the same.\n"
      "Ctrl+C / Ctrl+V copy and paste keys (onto the selected bone), Delete removes them.\n"
      "Right-click a key for easing.\n"
      "Double-click in an event row to add or edit an event; Shift+E adds one on the current frame.\n"
      "The hatched last column is the loop end: it is never shown, the cycle blends into it.\n"
      "Ctrl+wheel zooms the frames, Shift+wheel scrolls sideways.\n"
      "More in Help > Editing keys in the timeline."
   );
   ImGui::PopStyleColor();
}

// Widens (steps > 0) or narrows the frames from their width on screen, also when they were fitted.
void TimelinePanel::zoomFrames(float steps)
{
   _cellWidth = std::clamp(_shownCellWidth * std::pow(cellZoomStep, steps), theme::px(minimumCellWidth), theme::px(maximumCellWidth));
}

// Sizes and positions of the sheet's parts for this frame. The filmstrip crops to the figure,
// and the cells fill the width unless the user zoomed them.
TimelinePanel::SheetLayout TimelinePanel::computeLayout(Editor& editor, const Animation& a) const
{
   SheetLayout layout;
   layout.scroll = {ImGui::GetScrollX(), ImGui::GetScrollY()};
   // The cursor starts scrolled; the layout scrolls the rows and frames itself, and keeps the
   // header and the row names in place.
   const ImVec2 cursor = ImGui::GetCursorScreenPos();
   layout.origin = {cursor.x + layout.scroll.x, cursor.y + layout.scroll.y};
   layout.visible = ImGui::GetContentRegionAvail();
   layout.labelWidth = theme::px(labelWidth);
   layout.rulerHeight = theme::px(rulerHeight);
   layout.rowHeight = theme::px(rowHeight);
   const float fitted = (layout.visible.x - layout.labelWidth) / static_cast<float>(a.frameCount + 1);
   layout.cellWidth =
      (_cellWidth > 0) ? _cellWidth : std::clamp(std::floor(fitted), theme::px(minimumCellWidth), theme::px(fittedCellMaximum));
   layout.thumbUvMin = _filmstrip.uvMin();
   layout.thumbUvMax = _filmstrip.uvMax();
   layout.thumbAspect = std::max(minimumThumbAspect, _filmstrip.aspect());
   layout.thumbHeight = std::clamp(layout.cellWidth / layout.thumbAspect, theme::px(minimumThumbHeight), theme::px(maximumThumbHeight));
   layout.headerHeight = layout.rulerHeight + layout.thumbHeight;
   return layout;
}

void TimelinePanel::drawSheet(Editor& editor, Animation& a)
{
   const ImGuiIO& io = ImGui::GetIO();
   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().sheetBackground);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar | (io.KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0);
   ImGui::BeginChild("sheet", {0, 0}, ImGuiChildFlags_Borders, flags);
   ImGui::PopStyleVar();

   const SheetLayout layout = computeLayout(editor, a);

   // While keys are dragged, the sheet shows where they would land.
   const bool isDraggingKeys = (_drag == Drag::MoveKeys) || (_drag == Drag::StretchKeys);
   Animation dragged;
   KeySelection shownSelection = editor.selectedKeys;
   if (isDraggingKeys)
   {
      dragged = a;
      shownSelection = applyKeyDrag(dragged, editor.selectedKeys, keyDragFrame(a, layout));
   }
   const std::vector<KeyRow> rows = buildRows(editor.rig(), isDraggingKeys ? dragged : a, _expandedBones);
   scrollToSelectedRow(editor, rows, layout);

   // The scrolled content, then one button over the visible part for the mouse.
   const ImVec2 content{layout.labelWidth + layout.cellWidth * (a.frameCount + 1), layout.headerHeight + layout.rowHeight * rows.size()};
   ImGui::Dummy(content);
   ImGui::SetCursorScreenPos(layout.origin);
   ImGui::InvisibleButton(
      "sheet",
      {std::max(1.0f, layout.visible.x), std::max(1.0f, layout.visible.y)},
      ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight
   );
   const bool hovered = ImGui::IsItemHovered();

   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 visibleMax{layout.origin.x + layout.visible.x, layout.origin.y + layout.visible.y};
   draw->PushClipRect({layout.origin.x + layout.labelWidth, layout.origin.y + layout.headerHeight}, visibleMax, true);
   drawRows(editor, a, rows, shownSelection, layout);
   drawMarquee(layout);
   draw->PopClipRect();
   draw->PushClipRect({layout.origin.x + layout.labelWidth, layout.origin.y}, visibleMax, true);
   drawHeader(editor, a, layout);
   draw->PopClipRect();
   draw->PushClipRect(layout.origin, visibleMax, true);
   drawLabels(editor, rows, layout);
   draw->PopClipRect();

   drawSoundCorner(editor, layout);

   handleSheetMouse(editor, a, rows, layout, hovered);
   _shownCellWidth = layout.cellWidth;
   if (hovered && io.KeyCtrl && (io.MouseWheel != 0))
   {
      zoomFrames(io.MouseWheel);
   }
   drawKeyMenu(editor, a);
   ImGui::EndChild();
   ImGui::PopStyleColor();
}

// When another bone is selected, or the selected bone's row first appears (with its first key),
// the sheet scrolls just far enough to show the row.
void TimelinePanel::scrollToSelectedRow(const Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout)
{
   const auto row =
      std::ranges::find_if(rows, [&editor](const KeyRow& r) { return (r.kind == RowKind::Bone) && (r.index == editor.selectedBone()); });
   const int shownBone = (row == rows.end()) ? -1 : editor.selectedBone();
   if (shownBone == _scrolledToBone)
   {
      return;
   }
   _scrolledToBone = shownBone;
   if (shownBone < 0)
   {
      return;
   }
   // In the sheet's content: the row's top and bottom, and the part the rows are visible in.
   const float top = layout.headerHeight + static_cast<float>(std::distance(rows.begin(), row)) * layout.rowHeight;
   const float bottom = top + layout.rowHeight;
   const float visibleTop = layout.scroll.y + layout.headerHeight;
   const float visibleBottom = layout.scroll.y + layout.visible.y;
   if (top < visibleTop)
   {
      ImGui::SetScrollY(top - layout.headerHeight);
   }
   else if (bottom > visibleBottom)
   {
      ImGui::SetScrollY(bottom - layout.visible.y);
   }
}

// The sound of an event, drawn from each key for as long as it lasts.
void TimelinePanel::drawWaveforms(
   ImDrawList* draw,
   Editor& editor,
   const Animation& a,
   const KeyRow& row,
   const SheetLayout& layout,
   float rowTop
) const
{
   const Sound* sound = editor.project().sound(editor.project().spine.rig.events[static_cast<size_t>(row.index)].audio);
   if ((sound == nullptr) || sound->peaks.empty())
   {
      return;
   }
   const float middle = rowTop + layout.rowHeight * 0.5f;
   const float tallest = layout.rowHeight * 0.5f - theme::px(1);
   const float step = theme::px(waveformStep);
   const float end = layout.frameX(a.frameCount);
   const double peaksPerPixel = a.frameMilliseconds / millisecondsPerSecond * soundPeaksPerSecond / layout.cellWidth;
   const ImU32 color = theme::color(theme::colors().key, waveformOpacity);
   for (const auto& key : a.events.at(row.index))
   {
      const float start = layout.frameX(key.frame) + layout.cellWidth * 0.5f;
      for (float x = start; x < end; x += step)
      {
         const auto first = static_cast<size_t>((x - start) * peaksPerPixel);
         if (first >= sound->peaks.size())
         {
            break;
         }
         const auto last = std::clamp(static_cast<size_t>((x + step - start) * peaksPerPixel), first + 1, sound->peaks.size());
         const float peak = *std::max_element(sound->peaks.begin() + first, sound->peaks.begin() + last);
         const float height = std::max(0.5f, tallest * std::min(1.0f, peak * static_cast<float>(key.value.volume)));
         draw->AddRectFilled({x, middle - height}, {x + step * 0.5f, middle + height}, color);
      }
   }
}

void TimelinePanel::drawRows(
   Editor& editor,
   const Animation& a,
   const std::vector<KeyRow>& rows,
   const KeySelection& selection,
   const SheetLayout& layout
)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float left = layout.frameX(0);
   const float right = layout.frameX(a.frameCount + 1);
   const float top = layout.rowY(0);
   const float bottom = std::max(layout.rowY(static_cast<int>(rows.size())), layout.origin.y + layout.visible.y);

   for (size_t r = 0; r < rows.size(); ++r)
   {
      const float y = layout.rowY(static_cast<int>(r));
      const bool selected = (rows[r].kind == RowKind::Bone) && (rows[r].index == editor.selectedBone());
      if (selected)
      {
         draw->AddRectFilled({left, y}, {right, y + layout.rowHeight}, theme::color(theme::colors().accent, 0.10f));
      }
      else if ((r % 2) == 1)
      {
         draw->AddRectFilled({left, y}, {right, y + layout.rowHeight}, theme::color(theme::colors().contrast, 0.02f));
      }
   }
   for (int f = 0; f <= a.frameCount + 1; ++f)
   {
      const float x = layout.frameX(f);
      draw->AddLine({x, top}, {x, bottom}, theme::color(theme::colors().contrast, ((f % rulerLabelEvery) == 0) ? 0.055f : 0.027f));
   }

   // The current frame's column and the loop end.
   const float frameX = layout.frameX(editor.frame());
   draw->AddRectFilled({frameX, top}, {frameX + layout.cellWidth, bottom}, theme::color(theme::colors().accent, 0.12f));
   const float endX = layout.frameX(a.frameCount);
   draw->AddRectFilled({endX, top}, {endX + layout.cellWidth, bottom}, theme::color(theme::colors().shadow, 0.235f));
   drawHatching(draw, {endX, top}, {endX + layout.cellWidth, bottom});

   for (size_t r = 0; r < rows.size(); ++r)
   {
      if (rows[r].kind == RowKind::Event)
      {
         drawWaveforms(draw, editor, a, rows[r], layout, layout.rowY(static_cast<int>(r)));
      }
   }

   // Keys: a frame's diamond is highlighted when any of its keys is selected.
   const float size = theme::px(keySize);
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const float y = layout.rowY(static_cast<int>(r)) + layout.rowHeight * 0.5f;
      const bool summary = rows[r].kind == RowKind::Summary;
      std::set<int> selectedFrames;
      for (const KeyRef& k : rows[r].keys)
      {
         if (selection.contains(k))
         {
            selectedFrames.insert(k.frame);
         }
      }
      for (int f : rows[r].frames())
      {
         const ImVec2 c{layout.frameX(f) + layout.cellWidth * 0.5f, y};
         const bool current = f == editor.frame();
         const float radius = current ? size + 1 : size;
         if (selectedFrames.contains(f))
         {
            drawDiamond(draw, c, radius, theme::color(theme::colors().accentHovered), theme::color(theme::colors().contrast));
         }
         else
         {
            drawDiamond(draw, c, radius, summary ? theme::color(theme::colors().text) : theme::color(theme::colors().key));
         }
      }
   }
   draw->AddLine(
      {frameX + layout.cellWidth * 0.5f, top}, {frameX + layout.cellWidth * 0.5f, bottom}, theme::color(theme::colors().accent, 0.8f), 1.5f
   );
}

void TimelinePanel::drawMarquee(const SheetLayout& layout) const
{
   if (_drag != Drag::Marquee)
   {
      return;
   }
   const ImVec2 start{_marqueeStart.x + layout.origin.x - layout.scroll.x, _marqueeStart.y + layout.origin.y - layout.scroll.y};
   const ImVec2 mouse = ImGui::GetMousePos();
   const ImVec2 min{std::min(start.x, mouse.x), std::min(start.y, mouse.y)};
   const ImVec2 max{std::max(start.x, mouse.x), std::max(start.y, mouse.y)};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(min, max, theme::color(theme::colors().accent, 0.12f), theme::px(marqueeRounding));
   draw->AddRect(min, max, theme::color(theme::colors().accent, 0.8f), theme::px(marqueeRounding));
}

void TimelinePanel::drawHeader(Editor& editor, const Animation& a, const SheetLayout& layout)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float top = layout.origin.y;
   const float thumbTop = top + layout.rulerHeight;
   const float bottom = top + layout.headerHeight;
   draw->AddRectFilled({layout.origin.x, top}, {layout.origin.x + layout.visible.x, bottom}, theme::color(theme::colors().panelBackground));

   guide_marks::area(
      "timeline:frames",
      {layout.frameX(0), top},
      {std::min(layout.frameX(a.frameCount), layout.origin.x + layout.visible.x - theme::px(guideMarkInset)), thumbTop}
   );

   const bool hasRoomForEveryLabel = layout.cellWidth >= theme::px(minimumLabeledCell);
   for (int f = 0; f <= a.frameCount; ++f)
   {
      const float x = layout.frameX(f);
      const bool current = f == editor.frame();
      const bool isEnd = f == a.frameCount;
      const ImVec2 thumbMin{x + 1, thumbTop + 1};
      const ImVec2 thumbMax{x + layout.cellWidth - 1, bottom - 2};

      // Ruler: every frame number when they fit, else every fifth.
      if (current)
      {
         draw->AddRectFilled({x, top + 2}, {x + layout.cellWidth, thumbTop - 1}, theme::color(theme::colors().accent), theme::px(3));
      }
      if (isEnd || hasRoomForEveryLabel || ((f % rulerLabelEvery) == 0) || current)
      {
         const std::string label = isEnd ? std::string("end") : std::to_string(f);
         const ImVec2 size = ImGui::CalcTextSize(label.c_str());
         const ImU32 color =
            current ? theme::color(theme::colors().onAccent) : theme::color(isEnd ? theme::colors().textFaint : theme::colors().textDim);
         draw->AddText({x + (layout.cellWidth - size.x) * 0.5f, top + (layout.rulerHeight - size.y) * 0.5f + 1}, color, label.c_str());
      }

      // Filmstrip.
      draw->AddRectFilled(thumbMin, thumbMax, theme::color(theme::colors().raisedBackground), theme::px(2));
      if (isEnd)
      {
         drawHatching(draw, thumbMin, thumbMax);
      }
      else if (const Texture* thumbnail = _filmstrip.picture(f))
      {
         const float w = thumbMax.x - thumbMin.x - 2;
         const float h = thumbMax.y - thumbMin.y - 2;
         const float drawW = std::min(w, h * layout.thumbAspect);
         const float drawH = drawW / layout.thumbAspect;
         const ImVec2 p{std::floor(thumbMin.x + 1 + (w - drawW) * 0.5f), std::floor(thumbMin.y + 1 + (h - drawH) * 0.5f)};
         draw->AddImage(thumbnail->id(), p, {p.x + drawW, p.y + drawH}, layout.thumbUvMin, layout.thumbUvMax);
      }
      if (current)
      {
         draw->AddRect(thumbMin, thumbMax, theme::color(theme::colors().accent), theme::px(2), 0, 2.0f);
      }
   }
   draw->AddLine(
      {layout.origin.x, bottom - 0.5f}, {layout.origin.x + layout.visible.x, bottom - 0.5f}, theme::color(theme::colors().border)
   );
}

// The editor's sound, in the corner left of the frame strip, where it takes no room from the buttons.
void TimelinePanel::drawSoundCorner(Editor& editor, const SheetLayout& layout)
{
   if (!sound_controls::isNeeded(editor))
   {
      return;
   }
   const ImVec2 cursor = ImGui::GetCursorPos();
   const float right = layout.origin.x + layout.labelWidth - theme::px(labelPadding);
   const float top = layout.origin.y + (layout.headerHeight - ImGui::GetFrameHeight()) * 0.5f;
   ImGui::SetCursorScreenPos({right - sound_controls::width(), top});
   sound_controls::draw(editor);
   ImGui::SetCursorPos(cursor);
}

void TimelinePanel::drawLabels(Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float left = layout.origin.x;
   const float right = left + layout.labelWidth;
   const float bottom = layout.origin.y + layout.visible.y;
   draw->AddRectFilled({left, layout.origin.y}, {right, bottom}, theme::color(theme::colors().panelBackground));

   draw->PushClipRect({left, layout.origin.y + layout.headerHeight}, {right, bottom}, true);
   const float padding = theme::px(labelPadding);
   const float iconWidth = ImGui::GetFontSize() * channelIndent;
   const ImVec2 mouse = ImGui::GetMousePos();
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const KeyRow& row = rows[r];
      const float y = layout.rowY(static_cast<int>(r));
      const bool selected = (row.kind == RowKind::Bone) && (row.index == editor.selectedBone());
      const bool hovered =
         (mouse.x >= left) && (mouse.x < right) && (mouse.y >= y) && (mouse.y < y + layout.rowHeight) && ImGui::IsWindowHovered();
      if (selected || hovered)
      {
         draw->AddRectFilled(
            {left, y},
            {right, y + layout.rowHeight},
            selected ? theme::color(theme::colors().accent, 0.22f) : theme::color(theme::colors().contrast, 0.04f)
         );
      }
      const float textY = y + (layout.rowHeight - ImGui::GetFontSize()) * 0.5f;
      float textX = left + padding;
      if (row.kind == RowKind::Bone)
      {
         draw->AddText({textX, textY}, theme::color(theme::colors().textDim), row.isExpanded ? ICON_FA_CARET_DOWN : ICON_FA_CARET_RIGHT);
         textX += ImGui::GetFontSize();
      }
      if (row.kind == RowKind::BoneChannel)
      {
         textX += ImGui::GetFontSize();
      }
      const ImU32 iconColor = theme::color((row.kind == RowKind::Summary) ? theme::colors().text : theme::colors().textFaint);
      draw->AddText({textX, textY}, iconColor, rowIcon(row.kind));
      ImFont* font = (row.kind == RowKind::Summary) ? theme::boldFont() : ImGui::GetFont();
      const ImU32 textColor = theme::color(
         ((row.kind == RowKind::Summary) || selected)
            ? theme::colors().text
            : ((row.kind == RowKind::BoneChannel) ? theme::colors().textFaint : theme::colors().textDim)
      );
      draw->AddText(font, ImGui::GetFontSize(), {textX + iconWidth, textY}, textColor, row.label.c_str());
   }
   draw->PopClipRect();

   // Corner over the ruler and filmstrip.
   draw->AddRectFilled(layout.origin, {right, layout.origin.y + layout.headerHeight}, theme::color(theme::colors().panelBackground));
   if (!sound_controls::isNeeded(editor))  // they take the place of the text
   {
      const std::string frames = std::to_string(editor.animation()->frameCount) + " frames";
      draw->AddText(
         {left + padding, layout.origin.y + layout.rulerHeight + (layout.thumbHeight - ImGui::GetFontSize()) * 0.5f},
         theme::color(theme::colors().textFaint),
         frames.c_str()
      );
   }
   draw->AddLine({right - 0.5f, layout.origin.y}, {right - 0.5f, bottom}, theme::color(theme::colors().border));
   draw->AddLine(
      {left, layout.origin.y + layout.headerHeight - 0.5f},
      {right, layout.origin.y + layout.headerHeight - 0.5f},
      theme::color(theme::colors().border)
   );
}

void TimelinePanel::handleSheetMouse(Editor& editor, Animation& a, const std::vector<KeyRow>& rows, const SheetLayout& layout, bool hovered)
{
   const ImGuiIO& io = ImGui::GetIO();
   const ImVec2 mouse = io.MousePos;
   const int mouseFrame = layout.frameAt(mouse.x, a.frameCount);
   const int mouseRow = layout.rowAt(mouse.y);
   const bool inLabels = mouse.x < layout.origin.x + layout.labelWidth;
   const bool inHeader = mouse.y < layout.origin.y + layout.headerHeight;
   const bool onRow = (mouseRow >= 0) && (mouseRow < static_cast<int>(rows.size()));
   const bool inKeys = !inLabels && !inHeader;
   const KeySelection keysUnderMouse = (inKeys && onRow) ? rows[mouseRow].keysOn(mouseFrame) : KeySelection{};

   const bool isOnEventRow = onRow && (rows[mouseRow].kind == RowKind::Event);
   if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !inLabels && inHeader)
   {
      editor.selectedKeys = keysOnFrame(a, mouseFrame);
   }
   else if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && inKeys && isOnEventRow)
   {
      _drag = Drag::None;
      editor.openEventPopup(mouseFrame, keysUnderMouse.empty() ? -1 : rows[mouseRow].index);
   }
   else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      if (inLabels && !inHeader && onRow)
      {
         handleLabelClick(editor, rows[mouseRow], mouse.x, layout);
      }
      else if (!inLabels && inHeader)
      {
         _drag = Drag::Scrub;
      }
      else if (inKeys)
      {
         editor.setFrame(mouseFrame);
         if (!keysUnderMouse.empty())
         {
            handleKeyClick(editor, keysUnderMouse);
            if (!io.KeyCtrl)
            {
               startKeyDrag(editor, mouseFrame);
            }
         }
         else
         {
            if (!io.KeyShift && !io.KeyCtrl)
            {
               editor.selectedKeys.clear();
            }
            _drag = Drag::Marquee;
            _marqueeStart = {mouse.x - layout.origin.x + layout.scroll.x, mouse.y - layout.origin.y + layout.scroll.y};
         }
      }
   }

   if (_drag == Drag::Scrub)
   {
      editor.setFrame(mouseFrame);
   }
   if ((_drag != Drag::None) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      finishDrag(editor, a, rows, layout, keyDragFrame(a, layout));
   }
   if ((_drag == Drag::MoveKeys) || (_drag == Drag::StretchKeys))
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
   }
   if (hovered && inKeys && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !keysUnderMouse.empty())
   {
      if (!std::ranges::includes(editor.selectedKeys, keysUnderMouse))
      {
         editor.selectedKeys = keysUnderMouse;
      }
      editor.setFrame(mouseFrame);
      ImGui::OpenPopup("key menu");
   }
   if (hovered && inLabels && !inHeader && onRow)
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
   }
}

// A click on a row name: the caret opens the bone's channels, the name selects the bone and the
// row's keys (Shift or Ctrl adds them).
void TimelinePanel::handleLabelClick(Editor& editor, const KeyRow& row, float mouseX, const SheetLayout& layout)
{
   const bool onCaret = mouseX < layout.origin.x + theme::px(labelPadding) + ImGui::GetFontSize();
   if ((row.kind == RowKind::Bone) && onCaret)
   {
      if (!_expandedBones.erase(row.index))
      {
         _expandedBones.insert(row.index);
      }
      return;
   }
   if ((row.kind == RowKind::Bone) || (row.kind == RowKind::BoneChannel))
   {
      editor.selectBone(row.index);
   }
   const ImGuiIO& io = ImGui::GetIO();
   if (!io.KeyShift && !io.KeyCtrl)
   {
      editor.selectedKeys.clear();
   }
   editor.selectedKeys.insert(row.keys.begin(), row.keys.end());
}

// Click picks the keys, Shift+click adds them, Ctrl+click toggles them.
void TimelinePanel::handleKeyClick(Editor& editor, const KeySelection& clicked)
{
   KeySelection& selection = editor.selectedKeys;
   const bool isSelected = std::ranges::includes(selection, clicked);
   const ImGuiIO& io = ImGui::GetIO();
   if (io.KeyCtrl && isSelected)
   {
      for (const KeyRef& k : clicked)
      {
         selection.erase(k);
      }
   }
   else if (io.KeyCtrl || io.KeyShift)
   {
      selection.insert(clicked.begin(), clicked.end());
   }
   else if (!isSelected)
   {
      selection = clicked;
   }
}

// Dragging moves the selection; Alt+dragging its first or last key stretches its timing.
void TimelinePanel::startKeyDrag(Editor& editor, int frame)
{
   _dragStartFrame = frame;
   _drag = Drag::MoveKeys;
   const auto [first, last] = std::ranges::minmax(editor.selectedKeys, {}, &KeyRef::frame);
   if (ImGui::GetIO().KeyAlt && (first.frame != last.frame))
   {
      _stretchPivotFrame = (frame == first.frame) ? last.frame : first.frame;
      _drag = Drag::StretchKeys;
   }
}

void TimelinePanel::finishDrag(Editor& editor, Animation& a, const std::vector<KeyRow>& rows, const SheetLayout& layout, int mouseFrame)
{
   if (_drag == Drag::Marquee)
   {
      const ImVec2 start{_marqueeStart.x + layout.origin.x - layout.scroll.x, _marqueeStart.y + layout.origin.y - layout.scroll.y};
      const ImVec2 mouse = ImGui::GetMousePos();
      const ImVec2 min{std::min(start.x, mouse.x), std::min(start.y, mouse.y)};
      const ImVec2 max{std::max(start.x, mouse.x), std::max(start.y, mouse.y)};
      for (size_t r = 0; r < rows.size(); ++r)
      {
         const float y = layout.rowY(static_cast<int>(r)) + layout.rowHeight * 0.5f;
         for (const KeyRef& k : rows[r].keys)
         {
            const float x = layout.frameX(k.frame) + layout.cellWidth * 0.5f;
            if ((x >= min.x) && (x <= max.x) && (y >= min.y) && (y <= max.y))
            {
               editor.selectedKeys.insert(k);
            }
         }
      }
   }
   const bool isDraggingKeys = (_drag == Drag::MoveKeys) || (_drag == Drag::StretchKeys);
   if (isDraggingKeys && (mouseFrame != _dragStartFrame))
   {
      const KeySelection dragged = editor.selectedKeys;
      editor.edit(
         (_drag == Drag::MoveKeys) ? "move keys" : "scale key timing", [&] { editor.selectedKeys = applyKeyDrag(a, dragged, mouseFrame); }
      );
      editor.setFrame((a.loopMode == LoopMode::Loop) ? wrapFrame(mouseFrame, a.frameCount) : mouseFrame);
   }
   _drag = Drag::None;
}

// Where the mouse drags keys to. In a loop, moved keys may be dragged past either end of the
// sheet: they come back in on the other side.
int TimelinePanel::keyDragFrame(const Animation& a, const SheetLayout& layout) const
{
   const float x = ImGui::GetMousePos().x;
   const bool canWrap = (_drag == Drag::MoveKeys) && (a.loopMode == LoopMode::Loop);
   return canWrap ? layout.frameUnder(x) : layout.frameAt(x, a.frameCount);
}

KeySelection TimelinePanel::applyKeyDrag(Animation& a, const KeySelection& selection, int mouseFrame) const
{
   if (_drag == Drag::StretchKeys)
   {
      const double factor = static_cast<double>(mouseFrame - _stretchPivotFrame) / (_dragStartFrame - _stretchPivotFrame);
      return scaleKeyTiming(a, selection, _stretchPivotFrame, std::max(0.0, factor));
   }
   return moveSelectedKeys(a, selection, mouseFrame - _dragStartFrame);
}

void TimelinePanel::drawKeyMenu(Editor& editor, Animation& a)
{
   if (!ImGui::BeginPopup("key menu"))
   {
      return;
   }
   ImGui::TextDisabled("Easing of the selected keys");
   const std::optional<Curve> current = sharedEasing(a, editor.selectedKeys);
   for (const EasingPreset& preset : easingPresets())
   {
      if (ImGui::MenuItem(preset.label, nullptr, current == preset.curve))
      {
         const Curve curve = preset.curve;
         editor.edit("set easing", [&] { setEasing(a, editor.selectedKeys, curve); });
      }
   }
   ImGui::Separator();
   const auto event = std::ranges::find(editor.selectedKeys, Channel::Event, &KeyRef::channel);
   if ((editor.selectedKeys.size() == 1) && (event != editor.selectedKeys.end()) && ImGui::MenuItem(ICON_FA_FLAG "  Edit event..."))
   {
      editor.openEventPopup(event->frame, event->target);
   }
   commandMenuItem(editor, ICON_FA_ANGLES_LEFT "  Offset cycle earlier", "Offset cycle of the selected rows a frame earlier");
   commandMenuItem(editor, ICON_FA_ANGLES_RIGHT "  Offset cycle later", "Offset cycle of the selected rows a frame later");
   commandMenuItem(editor, ICON_FA_EXPAND "  Stretch timing (slower)", "Stretch timing of selected keys (slower)");
   commandMenuItem(editor, ICON_FA_COMPRESS "  Squash timing (faster)", "Squash timing of selected keys (faster)");
   ImGui::Separator();
   commandMenuItem(editor, ICON_FA_COPY "  Copy keys", "Copy keys");
   commandMenuItem(editor, ICON_FA_PASTE "  Paste keys on this frame", "Paste keys");
   commandMenuItem(editor, ICON_FA_ERASER "  Delete keys", "Delete selected keys");
   ImGui::EndPopup();
}
