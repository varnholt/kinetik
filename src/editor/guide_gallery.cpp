#include "editor/guide_gallery.h"

#include <algorithm>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/editor.h"
#include "editor/guides.h"
#include "editor/help_pages.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float dialogWidth = 520.0f;
constexpr float rowHeight = 46.0f;
constexpr float rowPadding = 10.0f;
constexpr float rowRounding = 6.0f;
constexpr float rowGap = 4.0f;
constexpr float iconColumn = 34.0f;
constexpr float viewportMargin = 40.0f;

// What to do in bold, and a line about it below.
bool guideRow(const guides::Guide& guide)
{
   const ImVec2 size{ImGui::GetContentRegionAvail().x, theme::px(rowHeight)};
   const bool isClicked = ImGui::InvisibleButton(guide.id.c_str(), size);
   const ImVec2 min = ImGui::GetItemRectMin();
   const bool isHovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(
      min,
      ImGui::GetItemRectMax(),
      theme::color(isHovered ? theme::colors().fieldHovered : theme::colors().fieldBackground),
      theme::px(rowRounding)
   );
   const float line = ImGui::GetTextLineHeight();
   const float top = min.y + (size.y - 2 * line) * 0.5f;
   const float left = min.x + theme::px(rowPadding);
   draw->AddText({left, min.y + (size.y - line) * 0.5f}, theme::color(theme::colors().accentHovered), guide.icon.c_str());
   ImGui::PushFont(theme::boldFont());
   draw->AddText({left + theme::px(iconColumn), top}, theme::color(theme::colors().text), guide.name.c_str());
   ImGui::PopFont();
   draw->AddText({left + theme::px(iconColumn), top + line}, theme::color(theme::colors().textDim), guide.about.c_str());
   ImGui::Dummy({0, theme::px(rowGap)});
   return isClicked;
}

const guides::Guide* drawGuides()
{
   const guides::Guide* picked = nullptr;
   std::string group;
   for (const guides::Guide& guide : guides::all())
   {
      if (guide.group != group)
      {
         ui::heading(guide.group.c_str());
         group = guide.group;
      }
      picked = guideRow(guide) ? &guide : picked;
   }
   return picked;
}

void drawTutorials()
{
   ui::heading("Tutorials to read");
   for (const HelpPage& page : help_pages::tutorials())
   {
      if (ImGui::TextLink(page.command))
      {
         help_pages::open(page);
      }
   }
}
}  // namespace

void GuideGallery::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({std::min(theme::px(dialogWidth), viewport->WorkSize.x - theme::px(viewportMargin)), 0});
   bool isOpen = true;
   if (!ImGui::BeginPopupModal(windowName, &isOpen, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings))
   {
      return;
   }
   ui::beginDialogBody("guides", 0);
   ui::hint("Pick what you want to do. Kinetik leads you through it, one click at a time.");
   ImGui::Spacing();
   const guides::Guide* picked = drawGuides();
   drawTutorials();
   ui::endDialogBody();
   if ((picked != nullptr) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (picked != nullptr)
   {
      editor.startGuide(*picked);
   }
}
