#include "editor/ik_bend_button.h"

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float handleClearance = 12.0f;  // keeps the button off the handle, so dragging stays easy
constexpr float backgroundAlpha = 0.92f;
}  // namespace

void drawIkBendButton(Editor& editor, ImVec2 handle)
{
   const float size = ImGui::GetFrameHeight();
   const float offset = theme::px(handleClearance);
   ImGui::SetCursorScreenPos({handle.x + offset, handle.y - offset - size});
   ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, size * 0.5f);
   ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
   ImGui::PushStyleColor(
      ImGuiCol_Button,
      ImVec4{theme::colors().raisedBackground.x, theme::colors().raisedBackground.y, theme::colors().raisedBackground.z, backgroundAlpha}
   );
   ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().fieldHovered);
   ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::colors().fieldActive);
   const bool clicked = ImGui::Button(ICON_FA_RIGHT_LEFT "##flipBend", {size, size});
   ImGui::PopStyleColor(3);
   ImGui::PopStyleVar(2);
   ui::tooltip("Flip the bend: the elbow or knee bends the other way", "Shift+B");
   if (clicked)
   {
      editor.flipSelectedBend();
   }
}
