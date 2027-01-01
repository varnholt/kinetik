#include "editor/guide_card.h"

#include <algorithm>

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "editor/editor.h"
#include "editor/preview_panel.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float cardWidth = 340.0f;
constexpr float cardMargin = 8.0f;
constexpr float cardPadding = 14.0f;
constexpr float cardRounding = 8.0f;
constexpr float cardBorder = 1.5f;
constexpr float stripWidth = 760.0f;
constexpr float stripMargin = 6.0f;
constexpr float stripPadding = 10.0f;

// The card starts over the previews at the top right: no guide needs them, and the character on the
// stage stays in sight.
void placeCard()
{
   const ImGuiWindow* previews = ImGui::FindWindowByName(PreviewPanel::windowName);
   const ImGuiViewport* main = ImGui::GetMainViewport();
   const ImVec2 corner = (previews != nullptr) ? ImVec2{previews->Pos.x + previews->Size.x, previews->Pos.y}
                                               : ImVec2{main->WorkPos.x + main->WorkSize.x, main->WorkPos.y};
   const float margin = theme::px(cardMargin);
   const float belowTabs = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({corner.x - margin, corner.y + belowTabs + margin}, ImGuiCond_Always, {1, 0});
}
}  // namespace

void GuideCard::start(Editor& editor, const guides::Guide& guide)
{
   _walk.start(editor, guide);
   _isPlaced = false;
}

void GuideCard::draw(Editor& editor)
{
   if (!_walk.isRunning())
   {
      return;
   }
   // Waits for the end of a drag, so a hand or a joint can be moved as far as wanted.
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
   {
      _walk.followArtist(editor);
   }
   if (const ImGuiWindow* dialog = ImGui::GetTopMostAndVisiblePopupModal())
   {
      drawStrip(*dialog);
      return;
   }
   drawCard(editor);
}

void GuideCard::drawCard(Editor& editor)
{
   if (!_isPlaced)
   {
      placeCard();
   }
   ImGui::SetNextWindowSize({theme::px(cardWidth), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(cardPadding), theme::px(cardPadding)});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, theme::px(cardRounding));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, theme::px(cardBorder));
   ImGui::PushStyleColor(ImGuiCol_Border, theme::colors().warning);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().raisedBackground);
   bool isOpen = true;
   const std::string title = _walk.guide().icon + "  " + _walk.guide().name + "###guide";
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;
   if (ImGui::Begin(title.c_str(), &isOpen, flags))
   {
      _isPlaced = _isPlaced || (ImGui::IsWindowFocused() && ImGui::IsMouseDragging(ImGuiMouseButton_Left));
      if (_walk.isFinished())
      {
         drawEnding(editor);
      }
      else
      {
         drawStep(editor);
      }
   }
   ImGui::End();
   ImGui::PopStyleColor(2);
   ImGui::PopStyleVar(3);
   if (!isOpen)
   {
      _walk.stop();
   }
}

void GuideCard::drawStep(Editor& editor)
{
   const guides::Step& step = _walk.step();
   const bool isDone = _walk.isStepDone(editor);
   ImGui::TextDisabled("Step %d of %d", _walk.stepNumber(), static_cast<int>(_walk.guide().steps.size()));
   ui::heading(step.title.c_str());
   ImGui::TextWrapped("%s", step.text.c_str());
   ImGui::Spacing();
   if (step.shortcut.run && !isDone)
   {
      if (ui::primaryButton(step.shortcut.label.c_str()))
      {
         step.shortcut.run(editor);
      }
      ImGui::SameLine();
   }
   const bool goesOn = isDone ? ui::primaryButton("Next") : ImGui::Button("Skip this step");
   ui::tooltip(isDone ? "Go on when you like how it looks" : "Go on without doing it");
   if (goesOn)
   {
      _walk.next(editor);
   }
}

void GuideCard::drawEnding(Editor& editor)
{
   ui::heading(ICON_FA_CIRCLE_CHECK "  Done");
   ImGui::TextWrapped("%s", _walk.guide().ending.c_str());
   ImGui::Spacing();
   if (ui::primaryButton("Show me something else"))
   {
      editor.openGuides();
   }
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_BOOK_OPEN "  Read more"))
   {
      help_pages::open(_walk.guide().page);
   }
   ui::tooltip(_walk.guide().page.command);
}

// Drawn over everything: dialogs are as wide and high as the window allows.
void GuideCard::drawStrip(const ImGuiWindow& dialog) const
{
   if (_walk.isFinished() || (_walk.step().inDialog.windowName == nullptr) || (ImHashStr(_walk.step().inDialog.windowName) != dialog.ID))
   {
      return;  // this dialog has nothing to do with the step
   }
   const std::string& text = _walk.step().inDialog.text;
   const ImGuiViewport* main = ImGui::GetMainViewport();
   const float padding = theme::px(stripPadding);
   const float width = std::min(theme::px(stripWidth), main->Size.x - 2 * theme::px(stripMargin));
   const float textWidth = width - 2 * padding;
   const ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), nullptr, false, textWidth);
   const ImVec2 min{main->Pos.x + (main->Size.x - width) * 0.5f, main->Pos.y + theme::px(stripMargin)};
   const ImVec2 max{min.x + width, min.y + textSize.y + 2 * padding};
   ImDrawList* draw = ImGui::GetForegroundDrawList();
   draw->AddRectFilled(min, max, theme::color(theme::colors().raisedBackground), theme::px(cardRounding));
   draw->AddRect(min, max, theme::color(theme::colors().warning), theme::px(cardRounding), 0, theme::px(cardBorder));
   draw->AddText(
      ImGui::GetFont(),
      ImGui::GetFontSize(),
      {min.x + padding, min.y + padding},
      theme::color(theme::colors().text),
      text.c_str(),
      nullptr,
      textWidth
   );
}
