#include "editor/command_palette.h"

#include <cctype>
#include <cstdio>
#include <vector>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float paletteWidth = 580.0f;
constexpr float paletteTop = 0.16f;
constexpr int visibleRows = 10;
constexpr float rowGap = 4.0f;

// Positions in `text` of the characters of `query`, matched in order (case-insensitive);
// empty if the query does not match. Spaces in the query are skipped.
bool fuzzyMatch(const std::string& text, const char* query, std::vector<size_t>* positions)
{
   positions->clear();
   size_t at = 0;
   for (const char* q = query; *q != 0; ++q)
   {
      const char wanted = static_cast<char>(std::tolower(static_cast<unsigned char>(*q)));
      if (wanted == ' ')
      {
         continue;
      }
      while ((at < text.size()) && (std::tolower(static_cast<unsigned char>(text[at])) != wanted))
      {
         ++at;
      }
      if (at == text.size())
      {
         return false;
      }
      positions->push_back(at);
      ++at;
   }
   return true;
}

// Draws `text` with the matched characters in the accent colour.
void drawHighlighted(ImDrawList* draw, ImVec2 pos, const std::string& text, const std::vector<size_t>& positions)
{
   size_t next = 0;
   for (size_t i = 0; i < text.size(); ++i)
   {
      const bool matched = (next < positions.size()) && (positions[next] == i);
      if (matched)
      {
         ++next;
      }
      const char* c = text.c_str() + i;
      draw->AddText(pos, matched ? theme::color(theme::colors().accentHovered) : theme::color(theme::colors().text), c, c + 1);
      pos.x += ImGui::CalcTextSize(c, c + 1).x;
   }
}
}  // namespace

void CommandPalette::open(const std::string& query)
{
   _openRequested = true;
   std::snprintf(_query, sizeof(_query), "%s", query.c_str());
}

void CommandPalette::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _selected = 0;
      _openRequested = false;
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(
      {viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * paletteTop},
      ImGuiCond_Always,
      {0.5f, 0}
   );
   ImGui::SetNextWindowSize({std::min(theme::px(paletteWidth), viewport->WorkSize.x - theme::px(40)), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(8), theme::px(8)});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, theme::px(10));
   ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::colors().raisedBackground);
   _isOpen = ImGui::BeginPopup(windowName);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(2);
   if (!_isOpen)
   {
      return;
   }

   drawSearchField();
   const std::vector<Match> matches = findMatches(editor);
   moveSelection(static_cast<int>(matches.size()));
   const Command* chosen = drawMatchList(matches);

   ImGui::Separator();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
   ImGui::Text("  Up and Down to choose    Enter to run    Esc to close");
   ImGui::PopStyleColor();

   if (ImGui::IsKeyPressed(ImGuiKey_Enter) && !matches.empty())
   {
      chosen = matches[_selected].command;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_Escape) || (chosen != nullptr))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (chosen != nullptr)
   {
      chosen->run();
   }
}

// A magnifier and a frameless input, focused when the palette opens.
void CommandPalette::drawSearchField()
{
   ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::transparent);
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {theme::px(8), theme::px(8)});
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::TextUnformatted("  " ICON_FA_MAGNIFYING_GLASS);
   ImGui::PopStyleColor();
   ImGui::SameLine();
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::IsWindowAppearing())
   {
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::InputTextWithHint("##query", "Type a command", _query, sizeof(_query));
   ImGui::PopStyleVar();
   ImGui::PopStyleColor();
   ImGui::Separator();
}

// The enabled commands whose names match the query, with the matched characters.
std::vector<CommandPalette::Match> CommandPalette::findMatches(Editor& editor) const
{
   std::vector<Match> matches;
   std::vector<size_t> positions;
   for (const Command& c : editor.commands())
   {
      if (c.isEnabled() && fuzzyMatch(c.name, _query, &positions))
      {
         matches.push_back({&c, positions});
      }
   }
   return matches;
}

// Up and Down move the selection, kept inside the list.
void CommandPalette::moveSelection(int matchCount)
{
   if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
   {
      ++_selected;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
   {
      --_selected;
   }
   _selected = (matchCount == 0) ? 0 : std::clamp(_selected, 0, matchCount - 1);
}

// One row per match, the selected one highlighted. Returns the clicked command, if any.
const Command* CommandPalette::drawMatchList(const std::vector<Match>& matches)
{
   const Command* chosen = nullptr;
   const float rowHeight = ImGui::GetFrameHeight() + theme::px(rowGap);
   const float listHeight = rowHeight * std::min(visibleRows, std::max(1, static_cast<int>(matches.size())));
   ImGui::BeginChild("list", {0, listHeight});
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float rowWidth = ImGui::GetContentRegionAvail().x;
   for (size_t i = 0; i < matches.size(); ++i)
   {
      const Command& c = *matches[i].command;
      const bool isSelected = static_cast<int>(i) == _selected;
      const ImVec2 min = ImGui::GetCursorScreenPos();
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::InvisibleButton("row", {rowWidth, rowHeight}))
      {
         chosen = &c;
      }
      if (ImGui::IsItemHovered() && ((ImGui::GetIO().MouseDelta.x != 0) || (ImGui::GetIO().MouseDelta.y != 0)))
      {
         _selected = static_cast<int>(i);
      }
      ImGui::PopID();
      const ImVec2 max{min.x + rowWidth, min.y + rowHeight};
      if (isSelected)
      {
         draw->AddRectFilled(min, max, theme::color(theme::colors().accentSoft), theme::px(6));
         if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))
         {
            ImGui::SetScrollHereY();
         }
      }
      const float textY = min.y + (rowHeight - ImGui::GetFontSize()) * 0.5f;
      drawHighlighted(draw, {min.x + theme::px(10), textY}, c.name, matches[i].positions);
      if (!c.shortcutLabel.empty())
      {
         const float width = ui::keycapWidth(c.shortcutLabel.c_str());
         ImGui::SetCursorScreenPos({max.x - width - theme::px(10), textY - 1});
         ui::keycap(c.shortcutLabel.c_str());
         ImGui::SetCursorScreenPos({min.x, max.y});
      }
   }
   if (matches.empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
      ImGui::SetCursorPosX(theme::px(10));
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("No matching command");
      ImGui::PopStyleColor();
   }
   ImGui::EndChild();
   return chosen;
}
