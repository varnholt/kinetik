#include <algorithm>
#include <array>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/export_task.h"
#include "editor/live_link_panel.h"
#include "editor/theme.h"
#include "editor/widgets.h"

// The status bar: what is being edited on the left, the last message on the right.

namespace
{
constexpr const char* recentMessagesPopup = "Recent messages";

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
   if (message.empty())
   {
      _statusLog.dismiss();
      return;
   }
   _statusLog.add(message, false);
}

void Editor::showError(const std::string& message)
{
   _status = message;
   _statusLog.add(message, true);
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
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().appBackground);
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
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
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
         ImGui::TextColored(theme::colors().warning, ICON_FA_TRIANGLE_EXCLAMATION "  Unkeyed changes: press K to key them");
      }
   }
   else
   {
      ImGui::TextUnformatted("No project open");
   }
   ImGui::PopStyleColor();
}

// A progress bar with a Cancel button while an export runs.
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

// Right side of the status bar: the last message, then a button for the recent ones. Information
// fades out; an error stays, in red, with a button to dismiss it.
void Editor::drawStatusMessage()
{
   const StatusMessage* message = _statusLog.latest();
   if (message == nullptr)
   {
      return;
   }
   const float alpha = _statusLog.visibility();
   const float buttonWidth = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
   const float textWidth = (alpha > 0.0f) ? ImGui::CalcTextSize(message->text.c_str()).x + ImGui::GetStyle().ItemSpacing.x : 0.0f;
   const float dismissWidth = ((alpha > 0.0f) && message->isError) ? buttonWidth : 0.0f;
   const float width = textWidth + dismissWidth + buttonWidth;
   const float start = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + theme::px(24);  // after the live link button
   const float end = ImGui::GetWindowWidth() - theme::px(12);
   ImGui::SameLine(std::max(start, end - width));
   if (alpha > 0.0f)
   {
      // A message longer than the room left is cut with "...", the whole of it in a tooltip.
      const float room = end - start - dismissWidth - buttonWidth - ImGui::GetStyle().ItemSpacing.x;
      const ImVec4 color = message->isError ? theme::colors().danger : theme::colors().text;
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{color.x, color.y, color.z, alpha});
      ui::textEllipsis(message->text.c_str(), room);
      ImGui::PopStyleColor();
      if (message->isError)
      {
         ImGui::SameLine();
         if (ui::iconButton(ICON_FA_XMARK "##dismiss", "Dismiss this message"))
         {
            _statusLog.dismiss();
         }
      }
      ImGui::SameLine();
   }
   if (ui::iconButton(ICON_FA_CLOCK_ROTATE_LEFT "##recent", "Recent messages"))
   {
      ImGui::OpenPopup(recentMessagesPopup);
   }
   drawRecentMessages();
}

// The recent messages, newest first, errors in red.
void Editor::drawRecentMessages()
{
   if (!ImGui::BeginPopup(recentMessagesPopup))
   {
      return;
   }
   ImGui::TextDisabled("Recent messages, newest first");
   ImGui::Separator();
   for (const StatusMessage& message : _statusLog.recent())
   {
      if (message.isError)
      {
         ImGui::TextColored(theme::colors().danger, ICON_FA_TRIANGLE_EXCLAMATION "  %s", message.text.c_str());
      }
      else
      {
         ImGui::TextUnformatted(message.text.c_str());
      }
   }
   ImGui::EndPopup();
}
