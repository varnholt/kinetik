// Asking Save, Discard or Cancel before unsaved changes would be lost.

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* popupName = "Unsaved changes";
constexpr float buttonWidth = 100.0f;
}  // namespace

void Editor::closeProjectThen(std::function<void()> closing)
{
   if (!hasUnsavedChanges())
   {
      closing();
      return;
   }
   _afterUnsavedChanges = std::move(closing);
   _isUnsavedChangesPopupRequested = true;
}

void Editor::answerUnsavedChanges(UnsavedChangesAnswer answer)
{
   std::function<void()> closing = std::move(_afterUnsavedChanges);
   _afterUnsavedChanges = nullptr;
   _isUnsavedChangesPopupRequested = false;
   if (!closing || (answer == UnsavedChangesAnswer::Cancel))
   {
      return;
   }
   if (answer == UnsavedChangesAnswer::Save)
   {
      if (needsSaveLocation())
      {
         chooseCharacterLocation();
      }
      else
      {
         saveProject();
      }
      if (hasUnsavedChanges())  // the save failed, or no place was chosen yet
      {
         showStatus("Not closed: the changes are not saved yet");
         return;
      }
   }
   closing();
}

void Editor::drawUnsavedChangesPopup()
{
   if (_isUnsavedChangesPopupRequested)
   {
      ImGui::OpenPopup(popupName);
      _isUnsavedChangesPopupRequested = false;
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
   {
      return;
   }
   const std::string name = hasProject() ? _project->projectFile().filename().string() : std::string("the project");
   ImGui::Text(ICON_FA_TRIANGLE_EXCLAMATION "  %s has changes that are not saved.", name.c_str());
   ui::hint("Save them before going on? Without saving they are lost.");
   ImGui::Spacing();
   const ImVec2 size{theme::px(buttonWidth), 0};
   std::optional<UnsavedChangesAnswer> answer;
   if (ui::primaryButton(ICON_FA_FLOPPY_DISK "  Save", size) || ImGui::IsKeyPressed(ImGuiKey_Enter))
   {
      answer = UnsavedChangesAnswer::Save;
   }
   ImGui::SameLine();
   if (ImGui::Button("Discard", size))
   {
      answer = UnsavedChangesAnswer::Discard;
   }
   ui::tooltip("Go on without saving: the changes are lost");
   ImGui::SameLine();
   if (ImGui::Button("Cancel", size) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      answer = UnsavedChangesAnswer::Cancel;
   }
   ui::tooltip("Keep the project open");
   if (answer)
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (answer)
   {
      answerUnsavedChanges(*answer);  // after the popup ends: going on may open dialogs of its own
   }
}
