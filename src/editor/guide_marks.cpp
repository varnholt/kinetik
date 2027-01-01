#include "editor/guide_marks.h"

#include <algorithm>
#include <utility>

#include <imgui_internal.h>

#include "editor/theme.h"

namespace
{
constexpr float gap = 2.0f;  // between a control and its outline
constexpr float thickness = 2.5f;
constexpr float rounding = 6.0f;

std::vector<std::string>& wantedNames()
{
   static std::vector<std::string> names;
   return names;
}

// The wanted names the panels have not scrolled to yet.
std::vector<std::string>& unseenNames()
{
   static std::vector<std::string> names;
   return names;
}
}  // namespace

void guide_marks::want(std::vector<std::string> names)
{
   unseenNames() = names;
   wantedNames() = std::move(names);
}

void guide_marks::item(std::string_view name)
{
   const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
   // Once: afterwards the artist may scroll away from it.
   if (std::erase(unseenNames(), name) > 0)
   {
      ImGui::ScrollToRect(ImGui::GetCurrentWindow(), rect, ImGuiScrollFlags_KeepVisibleEdgeY);
   }
   area(name, rect.Min, rect.Max);
}

void guide_marks::area(std::string_view name, ImVec2 min, ImVec2 max)
{
   if (std::ranges::find(wantedNames(), name) == wantedNames().end())
   {
      return;
   }
   // Kept inside what is visible of the panel: a list as wide as its panel shows all four sides.
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float space = theme::px(gap);
   const float line = theme::px(thickness);
   const ImVec2 clipMin = draw->GetClipRectMin();
   const ImVec2 clipMax = draw->GetClipRectMax();
   const ImVec2 from{std::max(min.x - space, clipMin.x + line * 0.5f), std::max(min.y - space, clipMin.y + line * 0.5f)};
   const ImVec2 to{std::min(max.x + space, clipMax.x - line * 0.5f), std::min(max.y + space, clipMax.y - line * 0.5f)};
   if ((from.x < to.x) && (from.y < to.y))
   {
      draw->AddRect(from, to, theme::color(theme::colors().warning), theme::px(rounding), 0, line);
   }
}
