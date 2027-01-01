#include "editor/preferences_dialog.h"

#include <string>

#include <imgui.h>

#include "editor/appearance_controls.h"
#include "editor/editor.h"
#include "editor/live_link_panel.h"
#include "editor/plugins_panel.h"
#include "editor/sound_controls.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float dialogWidth = 480.0f;
constexpr float pluginListHeight = 180.0f;
constexpr float buttonWidth = 96.0f;
}  // namespace

void PreferencesDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({theme::px(dialogWidth), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(18), theme::px(14)});
   const bool open = ImGui::BeginPopupModal(windowName, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
   ImGui::PopStyleVar();
   if (!open)
   {
      return;
   }
   ImGui::PushTextWrapPos(0.0f);
   ui::hint("These settings apply to every project and are kept between sessions.");
   ImGui::Spacing();
   const float footerHeight = ImGui::GetFrameHeightWithSpacing() + (ImGui::GetStyle().ItemSpacing.y * 2);
   ui::beginDialogBody("settings", footerHeight);
   if (ui::section("Appearance"))
   {
      appearance_controls::drawSettings(editor);
   }
   if (ui::section("Live link"))
   {
      editor.liveLinkPanel().drawSettings(editor);
   }
   if (editor.canPlaySounds() && ui::section("Sound"))
   {
      sound_controls::draw(editor);
   }
   if (ui::section("Plugins"))
   {
      ImGui::BeginChild("##plugins", {0, theme::px(pluginListHeight)}, ImGuiChildFlags_Borders);
      PluginsPanel::drawPluginList(editor);
      ImGui::EndChild();
   }
   if (ui::section("Recent files"))
   {
      drawRecentFiles(editor);
   }
   ImGui::Spacing();
   ui::hint(("Settings folder: " + editor.settingsFolder().string()).c_str());
   ui::endDialogBody();
   ImGui::PopTextWrapPos();
   ImGui::Separator();
   const float width = theme::px(buttonWidth);
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
   if (ui::primaryButton("Close", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ui::keepDialogInWindow();
   ImGui::EndPopup();
}

void PreferencesDialog::drawRecentFiles(Editor& editor)
{
   const size_t count = editor.recentFiles().size();
   ImGui::Text("%zu %s in File > Open recent", count, (count == 1) ? "file" : "files");
   ImGui::SameLine();
   ImGui::BeginDisabled(count == 0);
   if (ImGui::SmallButton("Clear the list"))
   {
      editor.clearRecentFiles();
   }
   ImGui::EndDisabled();
   ui::tooltip("Forgets the recent files; the files themselves stay");
}
