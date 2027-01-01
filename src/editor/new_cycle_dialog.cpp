#include "editor/new_cycle_dialog.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/cycle_tools.h"
#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float dialogWidth = 440.0f;
constexpr float labelWidth = 110.0f;
constexpr float buttonWidth = 96.0f;
constexpr int maxFrameCount = 240;
constexpr const char* defaultName = "animation";

// The entries of the "Start from" list after the setup pose (entry 0): the pose on the stage,
// then the saved poses in their order.
constexpr int startFromCurrent = 1;
constexpr int firstSavedPoseOption = 2;
}  // namespace

void NewCycleDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      suggestName(editor);
      _openRequested = false;
   }
   ImGui::SetNextWindowSize({theme::px(dialogWidth), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(16), theme::px(14)});
   const bool open = ImGui::BeginPopupModal(windowName, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
   ImGui::PopStyleVar();
   if (!open)
   {
      return;
   }
   drawFields(editor);
   ImGui::Checkbox("Two-step cycle (walk, run)", &_isTwoStepCycle);
   ui::tooltip("Key the first half, then build the second half from it, mirrored.", "Ctrl+M");
   ImGui::Spacing();
   ui::hint(
      "The start pose is keyed on frame 0 and on the loop end, so the cycle already loops. Pose the in-between frames; for two-step "
      "cycles, mirror the first half into the second (Ctrl+M)."
   );
   ImGui::Spacing();
   ImGui::Separator();
   ImGui::Spacing();

   const float width = theme::px(buttonWidth);
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width * 2 - ImGui::GetStyle().ItemSpacing.x);
   if (ImGui::Button("Cancel", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   const bool isCreateClicked = ui::primaryButton("Create", {width, 0});
   guide_marks::item("new animation:create");
   if (isCreateClicked || ImGui::IsKeyPressed(ImGuiKey_Enter))
   {
      createCycle(editor);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

// A name no animation of this character has yet, so two never share one.
void NewCycleDialog::suggestName(Editor& editor)
{
   if (!editor.hasProject())
   {
      return;
   }
   const auto isTaken = [&](const std::string& name)
   { return std::ranges::find(editor.project().spine.animations, name, &Animation::name) != editor.project().spine.animations.end(); };
   std::string name = defaultName;
   for (int number = 2; isTaken(name); ++number)
   {
      name = std::string(defaultName) + "_" + std::to_string(number);
   }
   std::snprintf(_name, sizeof(_name), "%s", name.c_str());
}

void NewCycleDialog::drawFields(Editor& editor)
{
   if (!ui::beginProperties("cycle", labelWidth))
   {
      return;
   }
   ui::property("Name");
   if (ImGui::IsWindowAppearing())
   {
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::InputText("##name", _name, sizeof(_name));
   ui::property("Frames");
   ImGui::InputInt("##frames", &_frameCount);
   _frameCount = std::clamp(_frameCount, 1, maxFrameCount);
   ui::property("Frame rate");
   ImGui::InputInt("##fps", &_framesPerSecond);
   _framesPerSecond = std::clamp(_framesPerSecond, 1, static_cast<int>(maxFramesPerSecond));
   ui::property("");
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
   ImGui::Text(
      "%d ms per frame, %.2f s per cycle",
      static_cast<int>(millisecondsPerSecond) / _framesPerSecond,
      _frameCount / static_cast<double>(_framesPerSecond)
   );
   ImGui::PopStyleColor();

   // A combo list: entries separated by a zero character, the list ended by two.
   std::string startOptions = "Setup pose";
   startOptions.push_back('\0');
   startOptions += "Current pose";
   startOptions.push_back('\0');
   for (const SavedPose& saved : editor.project().poses)
   {
      startOptions += "Pose: " + saved.name;
      startOptions.push_back('\0');
   }
   startOptions.push_back('\0');
   ui::property("Start from");
   ImGui::Combo("##start", &_startOption, startOptions.c_str());
   ui::endProperties();
}

Pose NewCycleDialog::startPose(Editor& editor) const
{
   if (_startOption == startFromCurrent)
   {
      return editor.pose();
   }
   if (_startOption >= firstSavedPoseOption)
   {
      return editor.project().poses[_startOption - firstSavedPoseOption].pose;
   }
   return setupPose(editor.rig());
}

void NewCycleDialog::createCycle(Editor& editor)
{
   const Pose start = startPose(editor);
   const std::string cycleName = _name;
   editor.edit(
      "new animation",
      [&]
      {
         Animation cycle = newCycle(cycleName, _frameCount, frameMillisecondsAt(_framesPerSecond));
         keyPose(editor.rig(), cycle, 0, start, KeyScope::Everything);
         closeLoop(editor.rig(), cycle);
         editor.project().spine.animations.push_back(cycle);
      }
   );
   editor.selectAnimation(static_cast<int>(editor.project().spine.animations.size()) - 1);
   if (_isTwoStepCycle)
   {
      editor.showStatus("Pose frames 0 to " + std::to_string(_frameCount / 2 - 1) + ", then press Ctrl+M to build the second half");
   }
}
