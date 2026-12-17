#include "editor/command_palette.h"

#include <cctype>
#include <vector>

#include "editor/editor.h"

namespace
{
// True if all characters of `query` appear in `text` in order (case-insensitive).
bool fuzzyMatches(const std::string& text, const char* query)
{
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
      ++at;
   }
   return true;
}
}  // namespace

void CommandPalette::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup("Commands");
      _query[0] = 0;
      _selected = 0;
      _openRequested = false;
   }
   const ImGuiViewport* vp = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 80}, ImGuiCond_Always, {0.5f, 0});
   ImGui::SetNextWindowSize({520, 0});
   _isOpen = ImGui::BeginPopup("Commands");
   if (!_isOpen)
   {
      return;
   }
   if (ImGui::IsWindowAppearing())
   {
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::SetNextItemWidth(-1);
   ImGui::InputTextWithHint("##query", "Type a command...", _query, sizeof(_query));

   std::vector<const Command*> matches;
   for (const Command& c : editor.commands())
   {
      if (fuzzyMatches(c.name, _query) && c.isEnabled())
      {
         matches.push_back(&c);
      }
   }
   if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
   {
      ++_selected;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
   {
      --_selected;
   }
   _selected = matches.empty() ? 0 : std::clamp(_selected, 0, static_cast<int>(matches.size()) - 1);

   const Command* chosen = nullptr;
   ImGui::BeginChild("list", {0, 320});
   for (size_t i = 0; i < matches.size(); ++i)
   {
      const bool isSelected = static_cast<int>(i) == _selected;
      if (ImGui::Selectable(matches[i]->name.c_str(), isSelected))
      {
         chosen = matches[i];
      }
      if (isSelected)
      {
         ImGui::SetScrollHereY();
      }
      ImGui::SameLine(ImGui::GetContentRegionAvail().x - 90);
      ImGui::TextDisabled("%s", matches[i]->shortcutLabel.c_str());
   }
   ImGui::EndChild();
   if (ImGui::IsKeyPressed(ImGuiKey_Enter) && !matches.empty())
   {
      chosen = matches[_selected];
   }
   if (ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   if (chosen != nullptr)
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (chosen != nullptr)
   {
      chosen->run();
   }
}
