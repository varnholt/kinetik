#include "editor/timeline_panel.h"

#include <climits>
#include <cmath>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "core/cycle_tools.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 150.0f;
constexpr float rulerHeight = 20.0f;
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
constexpr float playbackSpeedMinimum = 0.1f;
constexpr float playbackSpeedMaximum = 2.0f;

constexpr ImVec4 sheetBackground{0.094f, 0.098f, 0.110f, 1.0f};
const ImU32 outlineColor = IM_COL32(0, 0, 0, 160);

template <typename Value>
void collectFrames(const Keys<Value>& keys, std::vector<int>& frames)
{
   for (const auto& k : keys)
   {
      frames.push_back(k.frame);
   }
}

std::vector<KeyRow> buildRows(const Rig& rig, const Animation& a)
{
   std::vector<KeyRow> rows;
   KeyRow summary{"All keys", {}, RowKind::Summary};
   for (const auto& [bone, t] : a.bones)
   {
      KeyRow row{rig.bones[bone].name, {}, RowKind::Bone, bone};
      collectFrames(t.rotate, row.frames);
      collectFrames(t.translate, row.frames);
      collectFrames(t.scale, row.frames);
      rows.push_back(row);
   }
   for (const auto& [slot, keys] : a.attachments)
   {
      KeyRow row{rig.slots[slot].name, {}, RowKind::Slot, slot};
      collectFrames(keys, row.frames);
      rows.push_back(row);
   }
   for (const auto& [constraint, keys] : a.ik)
   {
      KeyRow row{rig.ikConstraints[constraint].name, {}, RowKind::Ik, constraint};
      collectFrames(keys, row.frames);
      rows.push_back(row);
   }
   for (const KeyRow& row : rows)
   {
      summary.frames.insert(summary.frames.end(), row.frames.begin(), row.frames.end());
   }
   rows.insert(rows.begin(), summary);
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
      case RowKind::Slot:
         return ICON_FA_IMAGE;
      case RowKind::Ik:
         return ICON_FA_LINK;
   }
   return "";
}

void drawDiamond(ImDrawList* draw, ImVec2 c, float r, ImU32 color)
{
   draw->AddQuadFilled({c.x, c.y - r - 1}, {c.x + r + 1, c.y}, {c.x, c.y + r + 1}, {c.x - r - 1, c.y}, outlineColor);
   draw->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, color);
}

// The part of the cell the sprite frames draw into, as texture coordinates, so the filmstrip
// shows the figure large instead of the empty cell around it.
struct ThumbnailCrop
{
   ImVec2 uvMin{0, 0};
   ImVec2 uvMax{1, 1};
   float aspect = 1;  // width over height, in sprite pixels
};

ThumbnailCrop filmstripCrop(Editor& editor, int frameCount)
{
   int minX = INT_MAX;
   int minY = INT_MAX;
   int maxX = -1;
   int maxY = -1;
   int width = 0;
   int height = 0;
   for (int f = 0; f < frameCount; ++f)
   {
      const RenderedFrame* r = editor.cachedFrame(f);
      if (r == nullptr)
      {
         continue;
      }
      const Image& sprite = r->sprite;
      width = sprite.width;
      height = sprite.height;
      for (int y = 0; y < sprite.height; ++y)
      {
         for (int x = 0; x < sprite.width; ++x)
         {
            if (sprite.at(x, y).a != 0)
            {
               minX = std::min(minX, x);
               minY = std::min(minY, y);
               maxX = std::max(maxX, x);
               maxY = std::max(maxY, y);
            }
         }
      }
   }
   if (maxX < 0)
   {
      return {};
   }
   // One pixel of air around the figure.
   minX = std::max(0, minX - 1);
   minY = std::max(0, minY - 1);
   maxX = std::min(width - 1, maxX + 1);
   maxY = std::min(height - 1, maxY + 1);
   const float w = static_cast<float>(width);
   const float h = static_cast<float>(height);
   return {
      {minX / w, minY / h}, {(maxX + 1) / w, (maxY + 1) / h}, static_cast<float>(maxX - minX + 1) / static_cast<float>(maxY - minY + 1)
   };
}

// Faint diagonal lines that mark the loop-end column as "not a real frame".
void drawHatching(ImDrawList* draw, ImVec2 min, ImVec2 max)
{
   const float step = theme::px(6);
   draw->PushClipRect(min, max, true);
   for (float x = min.x - (max.y - min.y); x < max.x; x += step)
   {
      draw->AddLine({x, max.y}, {x + (max.y - min.y), min.y}, IM_COL32(255, 255, 255, 10));
   }
   draw->PopClipRect();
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

void TimelinePanel::draw(Editor& editor)
{
   ImGui::Begin(windowName, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   Animation* a = editor.animation();
   if (a == nullptr)
   {
      ui::emptyState(ICON_FA_FILM, "Setup pose", "Pick an animation on the left, or create a new cycle (Ctrl+N), to animate.");
      ImGui::End();
      return;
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
      ImGui::PushStyleColor(ImGuiCol_Text, theme::accentHovered);
   }
   if (ui::iconButton(playing ? ICON_FA_PAUSE : ICON_FA_PLAY, playing ? "Pause" : "Play", "Space"))
   {
      editor.togglePlay();
   }
   if (playing)
   {
      ImGui::PopStyleColor();
   }
   ImGui::SameLine();
   commandButton(editor, ICON_FA_FORWARD_STEP, "Next frame", "Next frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_FORWARD_FAST, "Last frame", "Last frame");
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
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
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
   commandButton(editor, ICON_FA_SQUARE_PLUS, "Insert a frame here", "Insert a frame here");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_SQUARE_MINUS, "Delete this frame", "Delete this frame");
   ImGui::SameLine();
   commandButton(editor, ICON_FA_ERASER, "Delete keys on this frame", "Delete the keys on this frame");
}

void TimelinePanel::drawViewControls()
{
   const float width = ImGui::GetFrameHeight() * 2 + ImGui::GetStyle().ItemSpacing.x;
   const float right = ImGui::GetContentRegionMax().x - width;
   ImGui::SameLine();
   if (ImGui::GetCursorPosX() > right)
   {
      ImGui::NewLine();
      return;
   }
   ImGui::SetCursorPosX(right);
   if (ui::toggleButton(ICON_FA_LEFT_RIGHT, _cellWidth <= 0, "Fit all frames into the width (Ctrl+wheel over the frames zooms)"))
   {
      _cellWidth = 0;
   }
   ImGui::SameLine();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
   ui::iconButton(
      ICON_FA_CIRCLE_QUESTION,
      "Click or drag on the frame strip to scrub.\n"
      "Click a row name to select that bone.\n"
      "Drag a key on \"All keys\" to retime the frame.\n"
      "Right-click a key for easing.\n"
      "The hatched last column is the loop end: it is never shown, the cycle blends into it.\n"
      "Ctrl+wheel zooms the frames, Shift+wheel scrolls sideways."
   );
   ImGui::PopStyleColor();
}

// Sizes and positions of the sheet's parts for this frame. The filmstrip crops to the figure,
// and the cells fill the width unless the user zoomed them.
TimelinePanel::SheetLayout TimelinePanel::computeLayout(Editor& editor, const Animation& a) const
{
   SheetLayout layout;
   layout.origin = ImGui::GetCursorScreenPos();
   layout.visible = ImGui::GetContentRegionAvail();
   layout.scroll = {ImGui::GetScrollX(), ImGui::GetScrollY()};
   layout.labelWidth = theme::px(labelWidth);
   layout.rulerHeight = theme::px(rulerHeight);
   layout.rowHeight = theme::px(rowHeight);
   const float fitted = (layout.visible.x - layout.labelWidth) / static_cast<float>(a.frameCount + 1);
   layout.cellWidth =
      (_cellWidth > 0) ? _cellWidth : std::clamp(std::floor(fitted), theme::px(minimumCellWidth), theme::px(fittedCellMaximum));
   const ThumbnailCrop crop = filmstripCrop(editor, a.frameCount);
   layout.thumbUvMin = crop.uvMin;
   layout.thumbUvMax = crop.uvMax;
   layout.thumbAspect = std::max(minimumThumbAspect, crop.aspect);
   layout.thumbHeight = std::clamp(layout.cellWidth / layout.thumbAspect, theme::px(minimumThumbHeight), theme::px(maximumThumbHeight));
   layout.headerHeight = layout.rulerHeight + layout.thumbHeight;
   return layout;
}

void TimelinePanel::drawSheet(Editor& editor, Animation& a)
{
   const ImGuiIO& io = ImGui::GetIO();
   ImGui::PushStyleColor(ImGuiCol_ChildBg, sheetBackground);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar | (io.KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0);
   ImGui::BeginChild("sheet", {0, 0}, ImGuiChildFlags_Borders, flags);
   ImGui::PopStyleVar();

   const std::vector<KeyRow> rows = buildRows(editor.rig(), a);
   const SheetLayout layout = computeLayout(editor, a);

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
   drawRows(editor, a, rows, layout);
   draw->PopClipRect();
   draw->PushClipRect({layout.origin.x + layout.labelWidth, layout.origin.y}, visibleMax, true);
   drawHeader(editor, a, layout);
   draw->PopClipRect();
   draw->PushClipRect(layout.origin, visibleMax, true);
   drawLabels(editor, rows, layout);
   draw->PopClipRect();

   handleSheetMouse(editor, a, rows, layout, hovered);
   if (hovered && io.KeyCtrl && (io.MouseWheel != 0))
   {
      _cellWidth =
         std::clamp(layout.cellWidth * std::pow(cellZoomStep, io.MouseWheel), theme::px(minimumCellWidth), theme::px(maximumCellWidth));
   }
   drawKeyMenu(editor, a);
   ImGui::EndChild();
   ImGui::PopStyleColor();
}

void TimelinePanel::drawRows(Editor& editor, const Animation& a, const std::vector<KeyRow>& rows, const SheetLayout& layout)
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
         draw->AddRectFilled({left, y}, {right, y + layout.rowHeight}, theme::color(theme::accent, 0.10f));
      }
      else if ((r % 2) == 1)
      {
         draw->AddRectFilled({left, y}, {right, y + layout.rowHeight}, IM_COL32(255, 255, 255, 5));
      }
   }
   for (int f = 0; f <= a.frameCount + 1; ++f)
   {
      const float x = layout.frameX(f);
      draw->AddLine({x, top}, {x, bottom}, IM_COL32(255, 255, 255, ((f % rulerLabelEvery) == 0) ? 14 : 7));
   }

   // The current frame's column and the loop end.
   const float frameX = layout.frameX(editor.frame());
   draw->AddRectFilled({frameX, top}, {frameX + layout.cellWidth, bottom}, theme::color(theme::accent, 0.12f));
   const float endX = layout.frameX(a.frameCount);
   draw->AddRectFilled({endX, top}, {endX + layout.cellWidth, bottom}, IM_COL32(0, 0, 0, 60));
   drawHatching(draw, {endX, top}, {endX + layout.cellWidth, bottom});

   const float size = theme::px(keySize);
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const float y = layout.rowY(static_cast<int>(r)) + layout.rowHeight * 0.5f;
      const bool summary = rows[r].kind == RowKind::Summary;
      for (int f : rows[r].frames)
      {
         const ImVec2 c{layout.frameX(f) + layout.cellWidth * 0.5f, y};
         const bool current = f == editor.frame();
         drawDiamond(draw, c, current ? size + 1 : size, summary ? theme::color(theme::text) : theme::color(theme::key));
      }
   }
   draw->AddLine(
      {frameX + layout.cellWidth * 0.5f, top}, {frameX + layout.cellWidth * 0.5f, bottom}, theme::color(theme::accent, 0.8f), 1.5f
   );
}

void TimelinePanel::drawHeader(Editor& editor, const Animation& a, const SheetLayout& layout)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float top = layout.origin.y;
   const float thumbTop = top + layout.rulerHeight;
   const float bottom = top + layout.headerHeight;
   draw->AddRectFilled({layout.origin.x, top}, {layout.origin.x + layout.visible.x, bottom}, theme::color(theme::panelBackground));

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
         draw->AddRectFilled({x, top + 2}, {x + layout.cellWidth, thumbTop - 1}, theme::color(theme::accent), theme::px(3));
      }
      if (isEnd || hasRoomForEveryLabel || ((f % rulerLabelEvery) == 0) || current)
      {
         const std::string label = isEnd ? std::string("end") : std::to_string(f);
         const ImVec2 size = ImGui::CalcTextSize(label.c_str());
         const ImU32 color = current ? IM_COL32_WHITE : theme::color(isEnd ? theme::textFaint : theme::textDim);
         draw->AddText({x + (layout.cellWidth - size.x) * 0.5f, top + (layout.rulerHeight - size.y) * 0.5f + 1}, color, label.c_str());
      }

      // Filmstrip.
      draw->AddRectFilled(thumbMin, thumbMax, theme::color(theme::raisedBackground), theme::px(2));
      if (isEnd)
      {
         drawHatching(draw, thumbMin, thumbMax);
      }
      else if (RenderedFrame* r = editor.cachedFrame(f))
      {
         const float w = thumbMax.x - thumbMin.x - 2;
         const float h = thumbMax.y - thumbMin.y - 2;
         const float drawW = std::min(w, h * layout.thumbAspect);
         const float drawH = drawW / layout.thumbAspect;
         const ImVec2 p{std::floor(thumbMin.x + 1 + (w - drawW) * 0.5f), std::floor(thumbMin.y + 1 + (h - drawH) * 0.5f)};
         draw->AddImage(r->spriteTexture.id(), p, {p.x + drawW, p.y + drawH}, layout.thumbUvMin, layout.thumbUvMax);
      }
      if (current)
      {
         draw->AddRect(thumbMin, thumbMax, theme::color(theme::accent), theme::px(2), 0, 2.0f);
      }
   }
   draw->AddLine({layout.origin.x, bottom - 0.5f}, {layout.origin.x + layout.visible.x, bottom - 0.5f}, theme::color(theme::border));
}

void TimelinePanel::drawLabels(Editor& editor, const std::vector<KeyRow>& rows, const SheetLayout& layout)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float left = layout.origin.x;
   const float right = left + layout.labelWidth;
   const float bottom = layout.origin.y + layout.visible.y;
   draw->AddRectFilled({left, layout.origin.y}, {right, bottom}, theme::color(theme::panelBackground));

   draw->PushClipRect({left, layout.origin.y + layout.headerHeight}, {right, bottom}, true);
   const float padding = theme::px(8);
   const ImVec2 mouse = ImGui::GetMousePos();
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const KeyRow& row = rows[r];
      const float y = layout.rowY(static_cast<int>(r));
      const bool selected = (row.kind == RowKind::Bone) && (row.index == editor.selectedBone());
      const bool hovered = (row.kind == RowKind::Bone) && (mouse.x >= left) && (mouse.x < right) && (mouse.y >= y) &&
                           (mouse.y < y + layout.rowHeight) && ImGui::IsWindowHovered();
      if (selected || hovered)
      {
         draw->AddRectFilled(
            {left, y}, {right, y + layout.rowHeight}, selected ? theme::color(theme::accent, 0.22f) : IM_COL32(255, 255, 255, 10)
         );
      }
      const float textY = y + (layout.rowHeight - ImGui::GetFontSize()) * 0.5f;
      const ImU32 iconColor = theme::color((row.kind == RowKind::Summary) ? theme::text : theme::textFaint);
      draw->AddText({left + padding, textY}, iconColor, rowIcon(row.kind));
      ImFont* font = (row.kind == RowKind::Summary) ? theme::boldFont() : ImGui::GetFont();
      const ImU32 textColor = theme::color((row.kind == RowKind::Summary) || selected ? theme::text : theme::textDim);
      draw->AddText(font, ImGui::GetFontSize(), {left + padding + ImGui::GetFontSize() * 1.5f, textY}, textColor, row.label.c_str());
   }
   draw->PopClipRect();

   // Corner over the ruler and filmstrip.
   draw->AddRectFilled(layout.origin, {right, layout.origin.y + layout.headerHeight}, theme::color(theme::panelBackground));
   const std::string frames = std::to_string(editor.animation()->frameCount) + " frames";
   draw->AddText(
      {left + padding, layout.origin.y + layout.rulerHeight + (layout.thumbHeight - ImGui::GetFontSize()) * 0.5f},
      theme::color(theme::textFaint),
      frames.c_str()
   );
   draw->AddLine({right - 0.5f, layout.origin.y}, {right - 0.5f, bottom}, theme::color(theme::border));
   draw->AddLine(
      {left, layout.origin.y + layout.headerHeight - 0.5f},
      {right, layout.origin.y + layout.headerHeight - 0.5f},
      theme::color(theme::border)
   );
}

void TimelinePanel::handleSheetMouse(Editor& editor, Animation& a, const std::vector<KeyRow>& rows, const SheetLayout& layout, bool hovered)
{
   const ImVec2 mouse = ImGui::GetMousePos();
   const int mouseFrame = std::clamp(static_cast<int>(std::floor((mouse.x - layout.frameX(0)) / layout.cellWidth)), 0, a.frameCount);
   const int mouseRow = static_cast<int>(std::floor((mouse.y - layout.rowY(0)) / layout.rowHeight));
   const bool inLabels = mouse.x < layout.origin.x + layout.labelWidth;
   const bool inHeader = mouse.y < layout.origin.y + layout.headerHeight;
   const bool onRow = (mouseRow >= 0) && (mouseRow < static_cast<int>(rows.size()));

   if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      if (inLabels && !inHeader && onRow && (rows[mouseRow].kind == RowKind::Bone))
      {
         editor.selectBone(rows[mouseRow].index);
      }
      else if (!inLabels && inHeader)
      {
         _isScrubbing = true;
      }
      else if (!inLabels && !inHeader)
      {
         editor.setFrame(mouseFrame);
         if (onRow && (rows[mouseRow].kind == RowKind::Summary) && a.hasKeyAt(mouseFrame))
         {
            _dragFromFrame = mouseFrame;
         }
      }
   }
   if (_isScrubbing)
   {
      editor.setFrame(mouseFrame);
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
         _isScrubbing = false;
      }
   }
   if ((_dragFromFrame >= 0) && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
   {
      if (mouseFrame != _dragFromFrame)
      {
         const int from = _dragFromFrame;
         editor.edit("move keys", [&] { moveKeys(a, from, mouseFrame); });
         editor.setFrame(mouseFrame);
      }
      _dragFromFrame = -1;
   }
   if (_dragFromFrame >= 0)
   {
      drawDiamond(
         ImGui::GetWindowDrawList(),
         {layout.frameX(mouseFrame) + layout.cellWidth * 0.5f, layout.rowY(0) + layout.rowHeight * 0.5f},
         theme::px(keySize) + 2,
         theme::color(theme::key, 0.7f)
      );
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
   }
   if (hovered && !inLabels && !inHeader && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && a.hasKeyAt(mouseFrame))
   {
      editor.setFrame(mouseFrame);
      ImGui::OpenPopup("key menu");
   }
   if (hovered && inLabels && !inHeader && onRow && (rows[mouseRow].kind == RowKind::Bone))
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
   }
}

void TimelinePanel::drawKeyMenu(Editor& editor, Animation& a)
{
   if (!ImGui::BeginPopup("key menu"))
   {
      return;
   }
   ImGui::TextDisabled("Easing of the keys on frame %d", editor.frame());
   for (const EasingPreset& preset : easingPresets())
   {
      if (ImGui::MenuItem(preset.label))
      {
         const int frame = editor.frame();
         const Curve curve = preset.curve;
         editor.edit("set easing", [&] { setCurveAt(a, frame, curve); });
      }
   }
   ImGui::Separator();
   if (ImGui::MenuItem(ICON_FA_ERASER "  Delete keys", "Delete"))
   {
      const int frame = editor.frame();
      editor.edit("delete keys", [&] { removeKeysAt(a, frame); });
   }
   ImGui::EndPopup();
}
