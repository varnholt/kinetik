#include <algorithm>
#include <array>
#include <chrono>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/export_task.h"
#include "editor/live_link_panel.h"
#include "editor/theme.h"

// The status bar: what is being edited on the left, the last message on the right.

namespace
{
constexpr double statusSeconds = 6.0;
constexpr double statusFadeSeconds = 1.0;

const char* toolName(PoseTool tool)
{
   switch (tool)
   {
      case PoseTool::Pose:
         return "Pose tool";
      case PoseTool::Move:
         return "Move tool";
      case PoseTool::Chain:
         return "Chain tool";
      case PoseTool::Push:
         return "Push tool";
   }
   return "";
}
}  // namespace

void Editor::showStatus(const std::string& message)
{
   _status = message;
   _statusTime = std::chrono::steady_clock::now();
}

void Editor::drawStatusBar()
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const float height = ImGui::GetFrameHeight();
   ImGui::SetNextWindowPos({viewport->WorkPos.x, viewport->WorkPos.y + viewport->WorkSize.y - height});
   ImGui::SetNextWindowSize({viewport->WorkSize.x, height});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(12), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::appBackground);
   ImGui::Begin("##status", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);
   ImGui::AlignTextToFramePadding();
   drawEditingState();
   ImGui::SameLine(0, theme::px(24));
   _liveLinkPanel->drawStatusButton(*this);
   if (isExporting())
   {
      ImGui::SameLine(0, theme::px(24));
      drawExportProgress();
   }
   else
   {
      drawStatusMessage();
   }
   ImGui::End();
}

// Left side of the status bar: what is being edited, with which tool, and unkeyed changes.
void Editor::drawEditingState()
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
   if (hasProject())
   {
      const Animation* a = animation();
      if (_isRigMode)
      {
         static constexpr std::array<const char*, 5> rigToolNames{
            "Arrange parts", "Draw bones", "Draw paths", "Mesh points", "Paint weights"
         };
         ImGui::Text(ICON_FA_PERSON_RAYS "  Rig mode    %s", rigToolNames[static_cast<size_t>(rigTool)]);
      }
      else if (a != nullptr)
      {
         ImGui::Text(ICON_FA_FILM "  %s    Frame %d / %d    %s", a->name.c_str(), _frame, a->frameCount, toolName(tool));
      }
      else
      {
         ImGui::Text(ICON_FA_PERSON "  Setup pose    %s", toolName(tool));
      }
      if (hasUnkeyedChanges())
      {
         ImGui::SameLine(0, theme::px(16));
         ImGui::TextColored(theme::warning, ICON_FA_TRIANGLE_EXCLAMATION "  Unkeyed changes: press K to key them");
      }
   }
   else
   {
      ImGui::TextUnformatted("No project open");
   }
   ImGui::PopStyleColor();
}

// Right side of the status bar: the last message, fading out.
void Editor::drawExportProgress()
{
   constexpr float barWidth = 220;
   constexpr float percent = 100;
   const float progress = _exportTask->progress();
   const std::string overlay = "Exporting... " + std::to_string(static_cast<int>(progress * percent)) + " %";
   ImGui::ProgressBar(progress, {theme::px(barWidth), 0}, overlay.c_str());
   ImGui::SameLine();
   if (ImGui::SmallButton("Cancel##export"))
   {
      cancelExport();
   }
}

void Editor::drawStatusMessage()
{
   const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - _statusTime).count();
   if (!_status.empty() && (age < statusSeconds))
   {
      const float alpha = static_cast<float>(std::clamp((statusSeconds - age) / statusFadeSeconds, 0.0, 1.0));
      const float width = ImGui::CalcTextSize(_status.c_str()).x;
      ImGui::SameLine(std::max(ImGui::GetCursorPosX() + theme::px(24), ImGui::GetWindowWidth() - width - theme::px(12)));
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{theme::text.x, theme::text.y, theme::text.z, alpha});
      ImGui::TextUnformatted(_status.c_str());
      ImGui::PopStyleColor();
   }
}
