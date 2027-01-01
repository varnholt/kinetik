#include <algorithm>
#include <filesystem>

#include <IconsFontAwesome6.h>

#include "editor/animations_panel.h"
#include "editor/editor.h"
#include "editor/example_gallery.h"
#include "editor/file_dialog.h"
#include "editor/preview_panel.h"
#include "editor/properties_panel.h"
#include "editor/theme.h"
#include "editor/timeline_panel.h"
#include "editor/viewport_panel.h"
#include "editor/widgets.h"

// What the editor shows with no project open, and asking for a file to open.

namespace
{
constexpr float welcomeWidth = 520.0f;  // wide enough for the tagline on one line
constexpr float welcomeMargin = 40.0f;
constexpr float welcomeHeightWithoutRecent = 300.0f;
constexpr float welcomeOpenButtonHeight = 1.4f;  // in frame heights
constexpr float welcomeTopShare = 0.4f;          // share of the free height above the content
constexpr float recentFolderGap = 24.0f;         // between a recent file's name and its folder
constexpr float recentFolderMargin = 6.0f;
constexpr float sectionGap = 12.0f;  // above the Examples and Recent headings
}  // namespace

void Editor::choosePathToOpen()
{
   if (!hasNativeFileDialog())
   {
      _openRequested = true;
   }
   else
   {
      askForFileToOpen(FileChoice::ProjectOrDrawing, [this](const std::filesystem::path& file) { openFile(file); });
   }
}

void Editor::drawWelcome()
{
   ImGui::Begin(ViewportPanel::windowName);
   const ImVec2 available = ImGui::GetContentRegionAvail();
   const float width = std::min(available.x - theme::px(welcomeMargin), theme::px(welcomeWidth));
   const float listHeight =
      static_cast<float>(_userSettings.recentFiles.size()) * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y);
   const float examplesHeight =
      examples().empty() ? 0.0f : theme::px(sectionGap) + ImGui::GetFrameHeight() + _exampleGallery->tilesHeight(width);
   const float contentHeight = theme::px(welcomeHeightWithoutRecent) + examplesHeight + listHeight;
   const float left = (available.x - width) * 0.5f;
   ImGui::SetCursorPos(
      {ImGui::GetCursorPosX() + left, ImGui::GetCursorPosY() + std::max(0.0f, (available.y - contentHeight) * welcomeTopShare)}
   );
   ImGui::BeginGroup();
   ImGui::PushFont(theme::titleFont());
   ImGui::TextUnformatted("Kinetik");
   ImGui::PopFont();
   ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
   ui::hint("Animate a cutout character, export smooth frames, game files, video or pixel art.");
   ImGui::PopTextWrapPos();
   ImGui::Dummy({0, theme::px(8)});
   if (ui::primaryButton(
          ICON_FA_FOLDER_OPEN "  Open project or Spine skeleton...", {width, ImGui::GetFrameHeight() * welcomeOpenButtonHeight}
       ))
   {
      choosePathToOpen();
   }
   ui::tooltip("A project (*.kinetik.json, *.puppet.json) or a Spine skeleton (*.json, *.skel)", "Ctrl+O");
   ImGui::Dummy({0, theme::px(2)});
   const float halfWidth = (width - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
   if (ImGui::Button(ICON_FA_PERSON_CIRCLE_PLUS "  New character", {halfWidth, ImGui::GetFrameHeight() * welcomeOpenButtonHeight}))
   {
      newCharacter();
   }
   ui::tooltip("Start from your own part images: drop them in, place the joints, connect them", "Ctrl+N");
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_SIGNS_POST "  Show me how...", {halfWidth, ImGui::GetFrameHeight() * welcomeOpenButtonHeight}))
   {
      openGuides();
   }
   ui::tooltip("Pick what you want to do: Kinetik leads you through it, one click at a time", "F1");
   drawExamples(width);
   ImGui::Dummy({0, theme::px(4)});
   for (const Importer& importer : _importers.all())
   {
      if (importer.startButton.empty())
      {
         continue;
      }
      if (ImGui::Button(importer.startButton.c_str(), {width, 0}))
      {
         runCommand(importer.fileMenuCommand);
      }
      ui::tooltip(importer.startTooltip.c_str());
   }
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
   ImGui::TextUnformatted("or drop any of these files onto this window");
   ImGui::PopStyleColor();
   if (!_userSettings.recentFiles.empty())
   {
      ImGui::Dummy({0, theme::px(sectionGap)});
      ui::heading("Recent");
      // A copy: opening a file reorders the list.
      for (const std::string& file : std::vector<std::string>(_userSettings.recentFiles))
      {
         drawRecentFileRow(file, width);
      }
   }
   ImGui::EndGroup();
   ImGui::End();

   for (const char* name : {AnimationsPanel::windowName, PreviewPanel::windowName, PropertiesPanel::windowName, TimelinePanel::windowName})
   {
      ImGui::Begin(name);
      ui::emptyState("", "No project open");
      ImGui::End();
   }
}

void Editor::drawExamples(float width)
{
   if (examples().empty())
   {
      return;
   }
   ImGui::Dummy({0, theme::px(sectionGap)});
   ui::heading("Start from an example");
   if (const Example* clicked = _exampleGallery->drawTiles(width))
   {
      openExample(*clicked);
   }
}

void Editor::drawRecentFileRow(const std::string& file, float width)
{
   const std::filesystem::path path(file);
   const std::string label = std::string(ICON_FA_FILE "  ") + path.filename().string();
   ImGui::PushID(file.c_str());
   if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_None, {width, ImGui::GetFrameHeight()}))
   {
      openProject(file);
   }
   ui::tooltip(file.c_str());
   // The folder, dim and right-aligned in the row, cut at the left when it is too long.
   const ImVec2 rowMin = ImGui::GetItemRectMin();
   const ImVec2 rowMax = ImGui::GetItemRectMax();
   const std::string folder = path.parent_path().string();
   const float nameEnd = rowMin.x + ImGui::CalcTextSize(label.c_str()).x + theme::px(recentFolderGap);
   const float folderWidth = ImGui::CalcTextSize(folder.c_str()).x;
   const float folderX = std::max(nameEnd, rowMax.x - folderWidth - theme::px(recentFolderMargin));
   const float textY = rowMin.y + (rowMax.y - rowMin.y - ImGui::GetFontSize()) * 0.5f;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect({nameEnd, rowMin.y}, rowMax, true);
   draw->AddText({folderX, textY}, theme::color(theme::colors().textFaint), folder.c_str());
   draw->PopClipRect();
   ImGui::PopID();
}

void Editor::drawOpenPopup()
{
   if (_openRequested)
   {
      ImGui::OpenPopup("Open");
      _openRequested = false;
   }
   if (!ImGui::BeginPopupModal("Open", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   ImGui::SetNextItemWidth(theme::px(420));
   ImGui::InputTextWithHint("##path", "path to a .kinetik.json, Spine .json, .psd or .aseprite", _openPath, sizeof(_openPath));
   if (ImGui::Button("Cancel"))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ui::primaryButton("Open"))
   {
      openFile(_openPath);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}
