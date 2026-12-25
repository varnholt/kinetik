#include <imgui_internal.h>

#include <algorithm>
#include <map>

#include "editor/animations_panel.h"
#include "editor/curve_panel.h"
#include "editor/editor.h"
#include "editor/main_toolbar.h"
#include "editor/properties_panel.h"
#include "editor/theme.h"
#include "editor/timeline_panel.h"
#include "editor/widgets.h"

// The dock space between the toolbar and the status bar, and the default layout of the panels.

void Editor::drawDockspace()
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const float top = MainToolbar::height();
   const float statusHeight = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + top});
   ImGui::SetNextWindowSize({viewport->WorkSize.x, viewport->WorkSize.y - top - statusHeight});
   ImGui::SetNextWindowViewport(viewport->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                  ImGuiWindowFlags_NoNavFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(4), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().appBackground);
   ImGui::Begin("##dockspace", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
   // The id names the layout version: a new set of panels gets its own default layout instead
   // of an old saved one that does not know them.
   const ImGuiID dockId = ImGui::GetID("main_dockspace_v3");
   if (_layoutResetRequested || (ImGui::DockBuilderGetNode(dockId) == nullptr))
   {
      buildDefaultLayout(dockId);
      _layoutResetRequested = false;
   }
   // A closable panel closes from its own tab, not from a second button at the dock's edge.
   ImGui::DockSpace(
      dockId, {0, 0}, ImGuiDockNodeFlags_NoWindowMenuButton | static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_NoCloseButton)
   );
   ImGui::End();
}

void Editor::buildDefaultLayout(ImGuiID dockspace)
{
   // Shares of the window, kept within sizes in which the panels' contents fit.
   constexpr float leftShare = 0.17f;
   constexpr float rightShare = 0.29f;
   constexpr float timelineShare = 0.36f;
   constexpr float propertiesShare = 0.44f;
   constexpr float leftWidth[] = {250.0f, 340.0f};
   constexpr float rightWidth[] = {340.0f, 560.0f};
   constexpr float timelineHeight[] = {220.0f, 420.0f};
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const ImVec2 size = viewport->WorkSize;
   // The left column is at least as wide as its tab names, so none of them is cut off.
   const float leftMin = std::max(theme::px(leftWidth[0]), tabNamesWidth(DockPlace::Left));
   const float left = std::clamp(size.x * leftShare, leftMin, std::max(leftMin, theme::px(leftWidth[1]))) / size.x;
   const float right = std::clamp(size.x * rightShare, theme::px(rightWidth[0]), theme::px(rightWidth[1])) / size.x;
   const float timeline = std::clamp(size.y * timelineShare, theme::px(timelineHeight[0]), theme::px(timelineHeight[1])) / size.y;

   ImGui::DockBuilderRemoveNode(dockspace);
   ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
   ImGui::DockBuilderSetNodeSize(dockspace, size);
   ImGuiID center = dockspace;
   const ImGuiID leftNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, left, nullptr, &center);
   ImGuiID rightNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, right / (1.0f - left), nullptr, &center);
   const ImGuiID bottomNode = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, timeline, nullptr, &center);
   const ImGuiID propertiesNode = ImGui::DockBuilderSplitNode(rightNode, ImGuiDir_Down, propertiesShare, nullptr, &rightNode);
   const std::map<DockPlace, ImGuiID> nodes{
      {DockPlace::Left, leftNode},
      {DockPlace::Centre, center},
      {DockPlace::Right, rightNode},
      {DockPlace::RightLower, propertiesNode},
      {DockPlace::Bottom, bottomNode}
   };
   for (const auto& panel : _panels)
   {
      if (const auto node = nodes.find(panel->dockPlace()); node != nodes.end())
      {
         ImGui::DockBuilderDockWindow(panel->title(), node->second);
      }
   }
   ImGui::DockBuilderFinish(dockspace);
   // The tabs shown first in their columns: what almost everyone starts with.
   bringToFront(AnimationsPanel::windowName);
   bringToFront(TimelinePanel::windowName);
   bringToFront(PropertiesPanel::windowName);
}

float Editor::tabNamesWidth(DockPlace place) const
{
   const ImGuiStyle& style = ImGui::GetStyle();
   float width = style.WindowPadding.x * 2;
   for (const auto& panel : _panels)
   {
      if (panel->dockPlace() == place)
      {
         width += ImGui::CalcTextSize(panel->title()).x + (style.FramePadding.x * 2) + style.ItemInnerSpacing.x;
      }
   }
   return width;
}

void Editor::toggleGraph()
{
   bringToFront(_curvePanel->isShown() ? TimelinePanel::windowName : CurvePanel::windowName);
}

void Editor::bringToFront(const char* windowName)
{
   _tabsToBringToFront[windowName] = framesToBringTabToFront;
}

// Focusing a docked window selects its tab on the next frame. Several tabs asked for at once
// come forward one after another, and before the first frames the dock layout is still being
// built and can pick its own tab: so each one is focused until it is on screen. Focusing a window
// also closes the dialogs and menus open over it, so the tabs wait while one is open.
void Editor::focusTabBeforeDrawing(const Panel& panel)
{
   if (_tabsToBringToFront.contains(panel.title()) && !ui::isPopupOpen())
   {
      ImGui::SetWindowFocus(panel.title());
   }
}

void Editor::forgetTabOnceShown(const Panel& panel)
{
   const auto request = _tabsToBringToFront.find(panel.title());
   if ((request == _tabsToBringToFront.end()) || ui::isPopupOpen())
   {
      return;
   }
   const ImGuiWindow* window = ImGui::FindWindowByName(panel.title());
   const bool isShown = (window != nullptr) && window->Active && (!window->DockIsActive || window->DockTabIsVisible);
   // A closed panel never shows: give up after a while rather than keep stealing the focus.
   if (isShown || (--request->second <= 0))
   {
      _tabsToBringToFront.erase(request);
   }
}
