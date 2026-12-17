#include "editor/export_dialog.h"

#include <string>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "exporters/export_all.h"

namespace
{
constexpr const char* popupName = "Export";
constexpr float dialogWidth = 560.0f;
constexpr float labelWidth = 130.0f;
constexpr float buttonWidth = 110.0f;

void inputText(const char* id, std::string& value)
{
   char buffer[512];
   std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
   if (ImGui::InputText(id, buffer, sizeof(buffer)))
   {
      value = buffer;
   }
}

void showInExplorer(const std::filesystem::path& folder)
{
#ifdef _WIN32
   ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
   (void)folder;
#endif
}
}  // namespace

void ExportDialog::setLastReport(const ExportReport& report)
{
   _written = static_cast<int>(report.written.size());
   _lastError = report.errors.empty() ? std::string() : report.errors.front();
}

void ExportDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(popupName);
      _openRequested = false;
      _written = -1;
      _lastError.clear();
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({theme::px(dialogWidth), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(18), theme::px(14)});
   const bool open = ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
   ImGui::PopStyleVar();
   if (!open)
   {
      return;
   }
   const int count = static_cast<int>(editor.project().spine.animations.size());
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textDim);
   ImGui::Text("Writes all %d animations with the settings below. They are saved with the project.", count);
   ImGui::PopStyleColor();
   ImGui::Spacing();
   drawDestination(editor);
   drawFiles(editor);
   drawResult(editor);
   ImGui::Spacing();
   ImGui::Separator();
   ImGui::Spacing();
   drawButtons(editor);
   ImGui::EndPopup();
}

void ExportDialog::drawDestination(Editor& editor)
{
   ExportSettings& e = editor.project().settings.exports;
   if (!ui::section("Destination") || !ui::beginProperties("destination", labelWidth))
   {
      return;
   }
   ui::property("Folder", "Relative to the project file");
   inputText("##folder", e.folder);
   ui::property("Sheet name", "File name of the sprite sheet, without .png");
   inputText("##sheet", e.sheetName);
   ui::property("Name prefix", "Animation names in the engine file are <prefix><animation>_r / _l, e.g. player_walk_r.");
   inputText("##prefix", e.namePrefix);
   ui::property("Engine texture", "The texture path written into the engine's animation JSON.");
   inputText("##texture", e.engineTexture);
   ui::property("");
   ImGui::PushStyleColor(ImGuiCol_Text, theme::textFaint);
   const std::string resolved = editor.project().resolve(e.folder).string();
   ImGui::TextWrapped("%s", resolved.c_str());
   ImGui::PopStyleColor();
   ui::endProperties();
   ImGui::Spacing();
}

void ExportDialog::drawFiles(Editor& editor)
{
   ExportSettings& e = editor.project().settings.exports;
   if (!ui::section("Files"))
   {
      return;
   }
   ImGui::Checkbox("Engine spriteset (sheet + animations JSON)", &e.engineSpriteset);
   ImGui::Checkbox("Aseprite / TexturePacker JSON", &e.asepriteSheet);
   ImGui::Checkbox("GIF per animation", &e.gifs);
   ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.55f);
   ImGui::BeginDisabled(!e.gifs);
   ImGui::AlignTextToFramePadding();
   ImGui::TextDisabled("Scale");
   ImGui::SameLine();
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::SliderInt("##gifscale", &e.gifScale, 1, 8, "%dx");
   ImGui::EndDisabled();
   ImGui::Checkbox("Sprite PNG per frame", &e.spriteFrames);
   ImGui::Checkbox("Large-art PNG per frame", &e.largeFrames);
   ImGui::Spacing();
   ImGui::PushFont(theme::boldFont());
   ImGui::TextUnformatted("Options");
   ImGui::PopFont();
   ImGui::Checkbox("Both directions (_r, and mirrored _l)", &e.bothDirections);
   ImGui::Checkbox("Merge repeated frames into longer ones", &e.mergeIdenticalFrames);
   ImGui::Spacing();
}

void ExportDialog::drawResult(Editor& editor)
{
   if (!_lastError.empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::danger);
      ImGui::TextWrapped(ICON_FA_TRIANGLE_EXCLAMATION "  %s", _lastError.c_str());
      ImGui::PopStyleColor();
   }
   else if (_written >= 0)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::success);
      ImGui::TextWrapped(ICON_FA_CIRCLE_CHECK "  Exported %d files.", _written);
      ImGui::PopStyleColor();
      ImGui::SameLine();
      if (ImGui::TextLink("Show folder"))
      {
         showInExplorer(editor.project().resolve(editor.project().settings.exports.folder));
      }
   }
}

void ExportDialog::drawButtons(Editor& editor)
{
   const float width = theme::px(buttonWidth);
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width * 2 - ImGui::GetStyle().ItemSpacing.x);
   if (ImGui::Button("Close", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ui::primaryButton(ICON_FA_FILE_EXPORT "  Export", {width, 0}) || (ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::GetIO().WantTextInput))
   {
      editor.exportAll();
   }
   ui::tooltip("Export all animations", "Enter");
}
