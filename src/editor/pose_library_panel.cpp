#include "editor/pose_library_panel.h"

#include <string>

#include <IconsFontAwesome6.h>

#include "core/cycle_tools.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

void PoseLibraryPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   drawSaveRow(editor);
   ImGui::Spacing();
   drawPoses(editor);
   ImGui::End();
}

void PoseLibraryPanel::drawSaveRow(Editor& editor)
{
   const float buttonWidth = ImGui::CalcTextSize(ICON_FA_PLUS "  Save pose").x + ImGui::GetStyle().FramePadding.x * 2;
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x);
   const bool entered = ImGui::InputTextWithHint("##name", "Pose name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue);
   ImGui::SameLine();
   if ((ImGui::Button(ICON_FA_PLUS "  Save pose", {buttonWidth, 0}) || entered) && (_name[0] != 0))
   {
      const Pose current = editor.pose();
      const std::string name = _name;
      editor.edit("save pose", [&] { editor.project().poses.push_back({name, current}); });
      editor.showStatus("Saved the pose " + name);
   }
   ui::tooltip("Stores the pose on the stage under this name");
}

void PoseLibraryPanel::drawPoses(Editor& editor)
{
   auto& poses = editor.project().poses;
   if (poses.empty())
   {
      ui::emptyState(ICON_FA_BOOKMARK, "No saved poses", "Pose the character, name the pose and save it to reuse it in any animation.");
      return;
   }
   const bool canKey = editor.animation() != nullptr;
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(4), theme::px(1)});
   for (size_t i = 0; i < poses.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      const std::string label = std::string(ICON_FA_BOOKMARK "   ") + poses[i].name;
      const float rowHeight = ImGui::GetFrameHeight();
      const float deleteWidth = ImGui::GetFrameHeight();
      if (ImGui::Selectable(
             label.c_str(),
             false,
             ImGuiSelectableFlags_AllowOverlap,
             {ImGui::GetContentRegionAvail().x - deleteWidth - theme::px(4), rowHeight}
          ) &&
          canKey)
      {
         const bool blend = ImGui::GetIO().KeyAlt;
         const Pose target = blend ? blendPoses(editor.pose(), poses[i].pose, 0.5) : poses[i].pose;
         editor.edit(
            blend ? "blend pose" : "apply pose",
            [&] { keyPose(editor.rig(), *editor.animation(), editor.frame(), target, KeyScope::Everything); }
         );
      }
      ui::tooltip(
         canKey ? "Click: key this pose on the current frame. Alt+click: blend halfway towards it."
                : "Pick an animation to key poses into it."
      );
      ImGui::SameLine();
      if (ui::iconButton(ICON_FA_TRASH, "Delete this pose"))
      {
         editor.edit("delete pose", [&] { poses.erase(poses.begin() + static_cast<long>(i)); });
         ImGui::PopID();
         break;
      }
      ImGui::PopID();
   }
   ImGui::PopStyleVar();
}
