#include "editor/widgets.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>

#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

#include "editor/theme.h"

namespace ui
{
namespace
{
constexpr float defaultLabelWidth = 96.0f;
constexpr float keycapPadding = 5.0f;
constexpr float tooltipWrapWidth = 320.0f;
constexpr float segmentInset = 2.0f;
constexpr float dialogMargin = 16.0f;  // free room between a dialog and the main window's edge
constexpr float smallestDialogBodyRows = 4.0f;

ImVec2 iconButtonSize()
{
   const float side = ImGui::GetFrameHeight();
   return {side, side};
}
}  // namespace

bool isPopupOpen()
{
   return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
}

void scrollIntoView()
{
   ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY | ImGuiScrollFlags_NoScrollParent);
}

void keyMarker(bool isKeyed)
{
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, isKeyed ? theme::colors().key : theme::colors().textFaint);
   ImGui::TextUnformatted(ICON_FA_DIAMOND);
   ImGui::PopStyleColor();
   tooltip(isKeyed ? "Keyed on this frame: a change edits this key" : "No key on this frame: the value comes from the keys around it");
   ImGui::SameLine();
}

void keycap(const char* shortcut)
{
   const ImVec2 textSize = ImGui::CalcTextSize(shortcut);
   const ImVec2 pos = ImGui::GetCursorScreenPos();
   const float padding = theme::px(keycapPadding);
   const ImVec2 size{textSize.x + padding * 2, textSize.y + 2};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, theme::color(theme::colors().fieldBackground), theme::px(3));
   draw->AddRect(pos, {pos.x + size.x, pos.y + size.y}, theme::color(theme::colors().border), theme::px(3));
   draw->AddText({pos.x + padding, pos.y + 1}, theme::color(theme::colors().textDim), shortcut);
   ImGui::Dummy(size);
}

float keycapWidth(const char* shortcut)
{
   return ImGui::CalcTextSize(shortcut).x + theme::px(keycapPadding) * 2;
}

void tooltip(const char* text, const char* shortcut)
{
   if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
   {
      return;
   }
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(8), theme::px(6)});
   ImGui::BeginTooltip();
   ImGui::PushTextWrapPos(theme::px(tooltipWrapWidth));
   ImGui::TextUnformatted(text);
   ImGui::PopTextWrapPos();
   if ((shortcut != nullptr) && (shortcut[0] != 0))
   {
      ImGui::SameLine();
      keycap(shortcut);
   }
   ImGui::EndTooltip();
   ImGui::PopStyleVar();
}

bool iconButton(const char* icon, const char* tip, const char* shortcut, bool enabled)
{
   ImGui::PushStyleColor(ImGuiCol_Button, theme::transparent);
   ImGui::BeginDisabled(!enabled);
   const bool clicked = ImGui::Button(icon, iconButtonSize());
   ImGui::EndDisabled();
   ImGui::PopStyleColor();
   tooltip(tip, shortcut);
   return clicked && enabled;
}

bool toggleButton(const char* icon, bool active, const char* tip, const char* shortcut)
{
   ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accentSoft : theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::colors().accentHovered : theme::colors().text);
   const bool clicked = ImGui::Button(icon, iconButtonSize());
   ImGui::PopStyleColor(2);
   tooltip(tip, shortcut);
   return clicked;
}

bool primaryButton(const char* label, ImVec2 size)
{
   ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
   ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().accentHovered);
   ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::colors().accentActive);
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().onAccent);
   ImGui::PushFont(theme::boldFont());
   const bool clicked = ImGui::Button(label, size);
   ImGui::PopFont();
   ImGui::PopStyleColor(4);
   return clicked;
}

float segmentedWidth(std::span<const Segment> segments)
{
   const float inset = theme::px(segmentInset);
   float width = inset;
   for (const Segment& s : segments)
   {
      width += ImGui::CalcTextSize(s.label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2 + inset;
   }
   return width;
}

bool segmented(const char* id, int* selected, std::span<const Segment> segments)
{
   ImGui::PushID(id);
   const ImGuiStyle& style = ImGui::GetStyle();
   const float inset = theme::px(segmentInset);
   const float height = ImGui::GetFrameHeight();
   const float width = segmentedWidth(segments);
   const ImVec2 start = ImGui::GetCursorScreenPos();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(start, {start.x + width, start.y + height}, theme::color(theme::colors().fieldBackground), style.FrameRounding);

   bool changed = false;
   float x = start.x + inset;
   for (int i = 0; i < static_cast<int>(segments.size()); ++i)
   {
      const Segment& s = segments[i];
      const float w = ImGui::CalcTextSize(s.label, nullptr, true).x + style.FramePadding.x * 2;
      const ImVec2 min{x, start.y + inset};
      const ImVec2 max{x + w, start.y + height - inset};
      ImGui::SetCursorScreenPos(min);
      ImGui::PushID(i);
      if (ImGui::InvisibleButton("##segment", {w, max.y - min.y}) && (*selected != i))
      {
         *selected = i;
         changed = true;
      }
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      const bool isSelected = *selected == i;
      if (isSelected)
      {
         draw->AddRectFilled(min, max, theme::color(theme::colors().accent), style.FrameRounding - 1);
      }
      else if (hovered)
      {
         draw->AddRectFilled(min, max, theme::color(theme::colors().fieldHovered), style.FrameRounding - 1);
      }
      const ImVec2 textSize = ImGui::CalcTextSize(s.label, nullptr, true);
      const ImU32 textColor =
         isSelected ? theme::color(theme::colors().onAccent) : theme::color(hovered ? theme::colors().text : theme::colors().textDim);
      draw->AddText(
         {min.x + (w - textSize.x) * 0.5f, start.y + (height - textSize.y) * 0.5f}, textColor, s.label, ImGui::FindRenderedTextEnd(s.label)
      );
      if (s.tip != nullptr)
      {
         tooltip(s.tip, s.shortcut);
      }
      x += w + inset;
   }
   ImGui::SetCursorScreenPos(start);
   ImGui::Dummy({width, height});
   ImGui::PopID();
   return changed;
}

void verticalSeparator()
{
   ImGui::SameLine();
   const ImVec2 pos = ImGui::GetCursorScreenPos();
   const float height = ImGui::GetFrameHeight();
   const float margin = height * 0.2f;
   ImGui::GetWindowDrawList()->AddLine(
      {pos.x, pos.y + margin}, {pos.x, pos.y + height - margin}, theme::color(theme::colors().border), 1.0f
   );
   ImGui::Dummy({1, height});
   ImGui::SameLine();
}

bool section(const char* label, bool defaultOpen)
{
   ImGui::PushStyleColor(ImGuiCol_Header, theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme::faded(theme::colors().contrast, 0.04f));
   ImGui::PushStyleColor(ImGuiCol_HeaderActive, theme::faded(theme::colors().contrast, 0.07f));
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {theme::px(4), theme::px(5)});
   ImGui::PushFont(theme::boldFont());
   ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen;
   if (defaultOpen)
   {
      flags |= ImGuiTreeNodeFlags_DefaultOpen;
   }
   const bool open = ImGui::TreeNodeEx(label, flags);
   ImGui::PopFont();
   ImGui::PopStyleVar();
   ImGui::PopStyleColor(3);
   return open;
}

bool beginProperties(const char* id, float labelWidth)
{
   if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings))
   {
      return false;
   }
   ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, theme::px((labelWidth > 0) ? labelWidth : defaultLabelWidth));
   ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
   return true;
}

void property(const char* label, const char* help)
{
   ImGui::TableNextRow();
   ImGui::TableSetColumnIndex(0);
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::TextUnformatted(label);
   ImGui::PopStyleColor();
   if (help != nullptr)
   {
      tooltip(help);
   }
   ImGui::TableSetColumnIndex(1);
   ImGui::SetNextItemWidth(-FLT_MIN);
}

void endProperties()
{
   ImGui::EndTable();
}

void emptyState(const char* icon, const char* title, const char* hint)
{
   const ImVec2 available = ImGui::GetContentRegionAvail();
   const float wrap = std::min(available.x - theme::px(24), theme::px(300));
   ImGui::PushFont(theme::titleFont());
   const ImVec2 iconSize = ImGui::CalcTextSize(icon);
   ImGui::PopFont();
   ImGui::PushFont(theme::boldFont());
   const ImVec2 titleSize = ImGui::CalcTextSize(title, nullptr, false, wrap);
   ImGui::PopFont();
   const ImVec2 hintSize = (hint != nullptr) ? ImGui::CalcTextSize(hint, nullptr, false, wrap) : ImVec2{0, 0};
   const float spacing = ImGui::GetStyle().ItemSpacing.y;
   const float total = iconSize.y + titleSize.y + hintSize.y + spacing * 2;
   const ImVec2 start = ImGui::GetCursorScreenPos();
   float y = start.y + std::max(0.0f, (available.y - total) * 0.45f);
   ImDrawList* draw = ImGui::GetWindowDrawList();

   ImGui::PushFont(theme::titleFont());
   draw->AddText({start.x + (available.x - iconSize.x) * 0.5f, y}, theme::color(theme::colors().textFaint), icon);
   ImGui::PopFont();
   y += iconSize.y + spacing;
   ImGui::PushFont(theme::boldFont());
   draw->AddText(
      ImGui::GetFont(),
      ImGui::GetFontSize(),
      {start.x + (available.x - titleSize.x) * 0.5f, y},
      theme::color(theme::colors().textDim),
      title,
      nullptr,
      wrap
   );
   ImGui::PopFont();
   y += titleSize.y + spacing;
   if (hint != nullptr)
   {
      draw->AddText(
         ImGui::GetFont(),
         ImGui::GetFontSize(),
         {start.x + (available.x - hintSize.x) * 0.5f, y},
         theme::color(theme::colors().textFaint),
         hint,
         nullptr,
         wrap
      );
   }
   ImGui::Dummy({available.x, std::max(available.y, 1.0f)});
}

void hint(const char* text)
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::TextWrapped("%s", text);
   ImGui::PopStyleColor();
}
void textEllipsis(const char* text, float maxWidth)
{
   const ImVec2 size = ImGui::CalcTextSize(text);
   if (size.x <= maxWidth)
   {
      ImGui::TextUnformatted(text);
      return;
   }
   const ImGuiWindow* window = ImGui::GetCurrentWindow();
   const ImVec2 cursor = ImGui::GetCursorScreenPos();
   const ImVec2 min{cursor.x, cursor.y + window->DC.CurrLineTextBaseOffset};
   const ImVec2 max{min.x + maxWidth, min.y + size.y};
   ImGui::ItemSize({maxWidth, size.y}, window->DC.CurrLineTextBaseOffset);
   if (!ImGui::ItemAdd({min, max}, 0))
   {
      return;
   }
   ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), min, max, max.x, max.x, text, nullptr, &size);
   if (ImGui::IsItemHovered())
   {
      tooltip(text);
   }
}

void heading(const char* text)
{
   ImGui::PushFont(theme::boldFont());
   ImGui::TextUnformatted(text);
   ImGui::PopFont();
}

void inputText(const char* id, std::string& value)
{
   char buffer[512];
   std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
   if (ImGui::InputText(id, buffer, sizeof(buffer)))
   {
      value = buffer;
   }
}
void beginDialogBody(const char* id, float footerHeight)
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const ImGuiWindow* dialog = ImGui::GetCurrentWindow();
   const float tallestDialog = viewport->WorkSize.y - (2 * theme::px(dialogMargin));
   const float tallest = tallestDialog - ImGui::GetCursorPosY() - footerHeight - dialog->WindowPadding.y;
   const float smallest = ImGui::GetFrameHeightWithSpacing() * smallestDialogBodyRows;
   ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, std::max(tallest, smallest)});
   ImGui::BeginChild(id, {0, 0}, ImGuiChildFlags_AutoResizeY);
}

void endDialogBody()
{
   ImGui::EndChild();
}

void keepDialogInWindow()
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const ImVec2 position = ImGui::GetWindowPos();
   const float height = ImGui::GetWindowHeight();
   const float bottom = viewport->WorkPos.y + viewport->WorkSize.y - theme::px(dialogMargin);
   if ((position.y + height) > bottom)
   {
      const float top = viewport->WorkPos.y + theme::px(dialogMargin);
      ImGui::SetWindowPos({position.x, std::max(top, bottom - height)});
   }
}
}  // namespace ui
