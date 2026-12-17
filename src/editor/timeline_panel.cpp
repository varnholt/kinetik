#include "editor/timeline_panel.h"

#include <string>
#include <vector>

#include "core/cycle_tools.h"
#include "editor/editor.h"

namespace
{
constexpr float labelWidth = 150.0f;
constexpr float rowHeight = 18.0f;
constexpr float keySize = 5.0f;
const ImU32 keyColor = IM_COL32(240, 200, 90, 255);
const ImU32 summaryKeyColor = IM_COL32(255, 255, 255, 255);
const ImU32 playheadColor = IM_COL32(255, 80, 80, 200);
const ImU32 loopEndColor = IM_COL32(255, 255, 255, 18);

struct KeyRow
{
   std::string label;
   std::vector<int> frames;
   bool isSummary = false;
};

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
   KeyRow summary{"All keys", {}, true};
   for (const auto& [bone, t] : a.bones)
   {
      KeyRow row{rig.bones[bone].name, {}, false};
      collectFrames(t.rotate, row.frames);
      collectFrames(t.translate, row.frames);
      collectFrames(t.scale, row.frames);
      rows.push_back(row);
   }
   for (const auto& [slot, keys] : a.attachments)
   {
      KeyRow row{"slot " + rig.slots[slot].name, {}, false};
      collectFrames(keys, row.frames);
      rows.push_back(row);
   }
   for (const auto& [constraint, keys] : a.ik)
   {
      KeyRow row{"ik " + rig.ikConstraints[constraint].name, {}, false};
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

void drawDiamond(ImDrawList* draw, ImVec2 c, float r, ImU32 color)
{
   draw->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, color);
}
}  // namespace

void TimelinePanel::draw(Editor& editor)
{
   ImGui::Begin("Timeline");
   Animation* a = editor.animation();
   if (a == nullptr)
   {
      ImGui::TextWrapped("Setup pose: pick an animation on the left, or create a new cycle (Ctrl+N), to animate.");
      ImGui::End();
      return;
   }
   drawTransport(editor);
   ImGui::BeginChild("rows", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
   drawFilmstrip(editor);
   drawKeyRows(editor);
   ImGui::EndChild();
   ImGui::End();
}

void TimelinePanel::drawTransport(Editor& editor)
{
   Animation& a = *editor.animation();
   if (ImGui::Button("|<"))
   {
      editor.setFrame(0);
   }
   ImGui::SameLine();
   if (ImGui::Button("<"))
   {
      editor.stepFrame(-1);
   }
   ImGui::SameLine();
   if (ImGui::Button(editor.isPlaying() ? "Pause" : "Play", {60, 0}))
   {
      editor.togglePlay();
   }
   ImGui::SameLine();
   if (ImGui::Button(">"))
   {
      editor.stepFrame(1);
   }
   ImGui::SameLine();
   ImGui::SetNextItemWidth(200);
   int frame = editor.frame();
   if (ImGui::SliderInt("##frame", &frame, 0, a.frameCount - 1, "frame %d"))
   {
      editor.setFrame(frame);
   }
   ImGui::SameLine();
   ImGui::SetNextItemWidth(90);
   ImGui::SliderFloat("Speed", &editor.view.playbackSpeed, 0.1f, 2.0f, "%.1fx");
   ImGui::SameLine();
   ImGui::Checkbox("Onion", &editor.view.onion.enabled);
   ImGui::SameLine();
   ImGui::SetNextItemWidth(60);
   ImGui::SliderInt("before", &editor.view.onion.before, 0, 4);
   ImGui::SameLine();
   ImGui::SetNextItemWidth(60);
   ImGui::SliderInt("after", &editor.view.onion.after, 0, 4);
   ImGui::SameLine();
   ImGui::SetNextItemWidth(80);
   ImGui::SliderFloat("Cell", &_cellWidth, 24.0f, 120.0f, "%.0f px");
   ImGui::TextDisabled("Click a frame to go there. Drag a key on \"All keys\" to retime it. Right-click a key for easing. "
                       "The shaded last column is the loop end: it is never shown, the cycle blends into it.");
}

void TimelinePanel::drawFilmstrip(Editor& editor)
{
   const Animation& a = *editor.animation();
   const CellLayout cell = editor.cell();
   const float thumbHeight = _cellWidth * cell.height / static_cast<float>(cell.width);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 origin = ImGui::GetCursorScreenPos();
   ImGui::Dummy({labelWidth, thumbHeight});
   draw->AddText({origin.x, origin.y + thumbHeight * 0.5f - 7}, IM_COL32(200, 200, 200, 255), "Frames");
   for (int f = 0; f <= a.frameCount; ++f)
   {
      ImGui::SameLine(0, 0);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::PushID(f);
      if (ImGui::InvisibleButton("thumb", {_cellWidth, thumbHeight}))
      {
         editor.setFrame(f);
      }
      ImGui::PopID();
      const ImVec2 q{p.x + _cellWidth, p.y + thumbHeight};
      draw->AddRectFilled(p, q, (f == editor.frame()) ? IM_COL32(70, 70, 100, 255) : IM_COL32(40, 40, 54, 255));
      if (f == a.frameCount)
      {
         draw->AddRectFilled(p, q, loopEndColor);
         draw->AddText({p.x + 4, p.y + 2}, IM_COL32(160, 160, 160, 255), "end");
         continue;
      }
      if (RenderedFrame* r = editor.cachedFrame(f))
      {
         draw->AddImage(r->spriteTexture.id(), p, q);
      }
      draw->AddRect(p, q, IM_COL32(0, 0, 0, 120));
   }
}

void TimelinePanel::drawKeyRows(Editor& editor)
{
   Animation& a = *editor.animation();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const std::vector<KeyRow> rows = buildRows(editor.rig(), a);
   const ImVec2 top = ImGui::GetCursorScreenPos();
   for (const KeyRow& row : rows)
   {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::Dummy({labelWidth + _cellWidth * (a.frameCount + 1), rowHeight});
      draw->AddText({p.x + 4, p.y + 2}, row.isSummary ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 180, 190, 255), row.label.c_str());
      draw->AddLine({p.x, p.y + rowHeight}, {p.x + labelWidth + _cellWidth * (a.frameCount + 1), p.y + rowHeight}, IM_COL32(255, 255, 255, 12));
      for (int f : row.frames)
      {
         const ImVec2 c{p.x + labelWidth + (f + 0.5f) * _cellWidth, p.y + rowHeight * 0.5f};
         drawDiamond(draw, c, keySize, row.isSummary ? summaryKeyColor : keyColor);
      }
   }
   const float height = rows.size() * rowHeight;
   draw->AddRectFilled({top.x + labelWidth + a.frameCount * _cellWidth, top.y}, {top.x + labelWidth + (a.frameCount + 1) * _cellWidth, top.y + height},
                       loopEndColor);
   const float playheadX = top.x + labelWidth + (editor.frame() + 0.5f) * _cellWidth;
   draw->AddLine({playheadX, top.y - 4}, {playheadX, top.y + height}, playheadColor, 2.0f);

   // Interaction over the summary row and the frame columns.
   const ImVec2 mouse = ImGui::GetMousePos();
   const bool overRows = ImGui::IsWindowHovered() && (mouse.y >= top.y) && (mouse.y < top.y + height) && (mouse.x > top.x + labelWidth);
   const int mouseFrame = static_cast<int>((mouse.x - top.x - labelWidth) / _cellWidth);
   const bool overSummary = overRows && (mouse.y < top.y + rowHeight);
   if (overRows && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      editor.setFrame(mouseFrame);
      if (overSummary && a.hasKeyAt(mouseFrame))
      {
         _dragFromFrame = mouseFrame;
      }
   }
   if ((_dragFromFrame >= 0) && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
   {
      const int to = std::clamp(mouseFrame, 0, a.frameCount);
      if (to != _dragFromFrame)
      {
         const int from = _dragFromFrame;
         editor.edit("move keys", [&] { moveKeys(a, from, to); });
         editor.setFrame(to);
      }
      _dragFromFrame = -1;
   }
   if (_dragFromFrame >= 0)
   {
      drawDiamond(draw, {top.x + labelWidth + (std::clamp(mouseFrame, 0, a.frameCount) + 0.5f) * _cellWidth, top.y + rowHeight * 0.5f}, keySize + 2,
                  IM_COL32(255, 220, 80, 160));
   }
   if (overRows && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && a.hasKeyAt(mouseFrame))
   {
      editor.setFrame(mouseFrame);
      ImGui::OpenPopup("key menu");
   }
   if (ImGui::BeginPopup("key menu"))
   {
      ImGui::TextDisabled("Keys on frame %d", editor.frame());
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
      if (ImGui::MenuItem("Delete keys", "Delete"))
      {
         const int frame = editor.frame();
         editor.edit("delete keys", [&] { removeKeysAt(a, frame); });
      }
      ImGui::EndPopup();
   }
}
