#include "editor/main_toolbar.h"

#include <array>
#include <string>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/skins_panel.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float barPaddingX = 10.0f;
constexpr float barPaddingY = 6.0f;
constexpr float searchWidth = 300.0f;
constexpr float groupSpacing = 6.0f;
}  // namespace

float MainToolbar::height()
{
   return ImGui::GetFrameHeight() + theme::px(barPaddingY) * 2;
}

void MainToolbar::draw(Editor& editor)
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->WorkPos);
   ImGui::SetNextWindowSize({viewport->WorkSize.x, height()});
   ImGui::SetNextWindowViewport(viewport->ID);
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav |
                                  ImGuiWindowFlags_NoScrollWithMouse;
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(barPaddingX), theme::px(barPaddingY)});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::colors().appBackground);
   ImGui::Begin("##toolbar", nullptr, flags);
   ImGui::PopStyleColor();
   ImGui::PopStyleVar(3);

   ImGui::BeginDisabled(!editor.hasProject());
   drawRigToggle(editor);
   ui::verticalSeparator();
   if (editor.isRigMode())
   {
      drawRigTools(editor);
   }
   else
   {
      drawTools(editor);
   }
   ui::verticalSeparator();
   drawHistory(editor);
   ui::verticalSeparator();
   ImGui::BeginDisabled(editor.isRigMode());
   drawKeying(editor);
   ImGui::EndDisabled();
   ImGui::EndDisabled();
   if (editor.hasProject() && !editor.rig().skins.empty())
   {
      ui::verticalSeparator();
      drawSkinSwitch(editor);
   }

   const float exportWidth = ImGui::CalcTextSize(ICON_FA_FILE_EXPORT "  Export").x + ImGui::GetStyle().FramePadding.x * 2 + theme::px(8);
   const float windowWidth = ImGui::GetWindowWidth();
   const float search = std::min(theme::px(searchWidth), windowWidth * 0.25f);
   const float searchX = std::max(ImGui::GetCursorPosX() + theme::px(16), (windowWidth - search) * 0.5f);
   ImGui::SameLine(searchX);
   drawCommandSearch(editor, search);

   ImGui::SameLine(windowWidth - exportWidth - ImGui::GetFrameHeight() - theme::px(barPaddingX + groupSpacing));
   if (ui::iconButton(ICON_FA_CIRCLE_QUESTION, "Show me how", "F1"))
   {
      editor.openGuides();
   }
   ImGui::SameLine(windowWidth - exportWidth - theme::px(barPaddingX));
   ImGui::BeginDisabled(!editor.hasProject());
   if (ui::primaryButton(ICON_FA_FILE_EXPORT "  Export", {exportWidth, 0}))
   {
      editor.openExportDialog();
   }
   guide_marks::item("toolbar:export");
   ImGui::EndDisabled();
   ui::tooltip("Export spritesheets, GIFs and frames", "Ctrl+E");
   ImGui::End();
}

// Rig mode builds the character, the rest of the editor animates it: one switch between them.
void MainToolbar::drawRigToggle(Editor& editor)
{
   const bool on = editor.isRigMode();
   ImGui::PushStyleColor(ImGuiCol_Button, on ? theme::colors().accentSoft : theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_Text, on ? theme::colors().accentHovered : theme::colors().text);
   if (ImGui::Button(ICON_FA_PERSON_RAYS "  Rig"))
   {
      editor.toggleRigMode();
   }
   guide_marks::item("toolbar:rig");
   ImGui::PopStyleColor(2);
   ui::tooltip(
      on ? "Rig mode is on: build the character. Click to go back to animating."
         : "Rig mode: put your character together from images, place the joints, mark hands and feet",
      "R"
   );
}

void MainToolbar::drawRigTools(Editor& editor)
{
   static constexpr std::array<ui::Segment, 5> tools{{
      {ICON_FA_ARROW_POINTER,
       "Arrange: drag a part to move it, its round dot to place its joint, the end of its bone to turn it. Drop a loose part's dot onto "
       "the part it hangs from.",
       "V"},
      {ICON_FA_BONE, "Draw bones: drag from a joint to draw a bone, for parts that need more bones than images.", "N"},
      {ICON_FA_BEZIER_CURVE,
       "Draw paths for tails and ropes: click to place points, drag to pull out handles, click the first point to close. The path moves "
       "with the picked bone.",
       "Shift+P"},
      {ICON_FA_DRAW_POLYGON,
       "Mesh: drag a point of a bending part to move it, double-click to add one, right-click to remove one. Make a part bend in the "
       "Rig panel.",
       "M"},
      {ICON_FA_PAINTBRUSH,
       "Weights: paint how strongly a bending part follows a bone. Red follows it fully, blue not at all. Hold Shift to paint less.",
       "Shift+W"},
   }};
   int selected = static_cast<int>(editor.rigTool);
   if (ui::segmented("rig tools", &selected, tools))
   {
      editor.rigTool = static_cast<RigTool>(selected);
   }
}

void MainToolbar::drawTools(Editor& editor)
{
   static constexpr std::array<ui::Segment, 4> tools{{
      {ICON_FA_ARROW_POINTER,
       "Pose tool: drag a bone to rotate it, drag hands and feet (IK), drag the root to move the body. Alt-drag bends a chain.",
       "Q"},
      {ICON_FA_UP_DOWN_LEFT_RIGHT,
       "Move tool: drag any bone to move it. Arrow keys nudge by one sprite pixel, Shift+arrows by one art pixel.",
       "W"},
      {ICON_FA_LINK, "Chain tool: drag a bone's tip and the bones above it bend to follow (Ctrl: three bones).", "E"},
      {ICON_FA_HAND_POINTER,
       "Push tool: drag a point of a bending part or a path to push it on this frame, for a bulge, a squash or a rope that "
       "swings. Make a part bend in Rig mode.",
       "D"},
   }};
   int selected = static_cast<int>(editor.tool);
   if (ui::segmented("tools", &selected, tools))
   {
      editor.tool = static_cast<PoseTool>(selected);
   }
}

void MainToolbar::drawHistory(Editor& editor)
{
   const std::string undoTip = editor.canUndo() ? "Undo " + editor.nextUndoLabel() : std::string("Nothing to undo");
   if (ui::iconButton(ICON_FA_ROTATE_LEFT, undoTip.c_str(), "Ctrl+Z", editor.canUndo()))
   {
      editor.undo();
   }
   ImGui::SameLine(0, theme::px(2));
   if (ui::iconButton(ICON_FA_ROTATE_RIGHT, "Redo", "Ctrl+Y or Ctrl+Shift+Z", editor.canRedo()))
   {
      editor.redo();
   }
}

void MainToolbar::drawKeying(Editor& editor)
{
   // Auto key is a record button: red while every change is keyed, so it is never on by surprise.
   const bool on = editor.isAutoKeyOn;
   ImGui::PushStyleColor(ImGuiCol_Button, on ? theme::colors().recordSoft : theme::transparent);
   ImGui::PushStyleColor(
      ImGuiCol_ButtonHovered,
      on ? ImVec4{theme::colors().record.x, theme::colors().record.y, theme::colors().record.z, 0.30f} : theme::colors().fieldHovered
   );
   ImGui::PushStyleColor(ImGuiCol_Text, on ? theme::colors().record : theme::colors().textDim);
   const char* label = on ? ICON_FA_CIRCLE "  Auto key" : ICON_FA_CIRCLE_DOT "  Auto key";
   if (ImGui::Button(label))
   {
      editor.runCommand("Toggle auto key");
   }
   guide_marks::item("toolbar:auto key");
   ImGui::PopStyleColor(3);
   ui::tooltip(
      on ? "Auto key is on: every change on the stage is keyed on the current frame."
         : "Auto key is off: changes stay unkeyed until you press K.",
      "Shift+K"
   );

   ImGui::SameLine(0, theme::px(groupSpacing));
   const bool canKey = editor.animation() != nullptr;
   ImGui::BeginDisabled(!canKey);
   const bool highlight = editor.hasUnkeyedChanges();
   if (highlight)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().key);
   }
   if (ImGui::Button(ICON_FA_DIAMOND "  Key"))
   {
      editor.keyCurrentPose();
   }
   if (highlight)
   {
      ImGui::PopStyleColor();
   }
   ImGui::EndDisabled();
   ui::tooltip("Key the full pose on this frame", "K");
}

// The skin on the stage, switched with one click; shown once the rig has more than one skin.
void MainToolbar::drawSkinSwitch(Editor& editor)
{
   const Rig& rig = editor.rig();
   const int shown = editor.shownSkin();
   const std::string label = std::string(ICON_FA_SHIRT "  ") + rig.skinName(shown);
   ImGui::SetNextItemWidth(ImGui::CalcTextSize(label.c_str()).x + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 3);
   if (ImGui::BeginCombo("##skin", label.c_str()))
   {
      for (int skin = defaultSkin; skin < static_cast<int>(rig.skins.size()); ++skin)
      {
         ImGui::PushID(skin);
         if (ImGui::Selectable(rig.skinName(skin).c_str(), skin == shown))
         {
            editor.showSkin(skin);
         }
         ImGui::PopID();
      }
      ImGui::Separator();
      if (ImGui::Selectable(ICON_FA_PEN "  Edit skins..."))
      {
         ImGui::SetWindowFocus(SkinsPanel::windowName);
      }
      ImGui::EndCombo();
   }
   ui::tooltip("The skin shown on the stage and in the previews");
}

void MainToolbar::drawCommandSearch(Editor& editor, float width)
{
   // Looks like a search field; opens the command palette, where every command can be found.
   const ImVec2 pos = ImGui::GetCursorScreenPos();
   const float h = ImGui::GetFrameHeight();
   const bool clicked = ImGui::InvisibleButton("##search", {width, h});
   const bool hovered = ImGui::IsItemHovered();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(
      pos,
      {pos.x + width, pos.y + h},
      theme::color(hovered ? theme::colors().fieldHovered : theme::colors().panelBackground),
      ImGui::GetStyle().FrameRounding
   );
   draw->AddRect(pos, {pos.x + width, pos.y + h}, theme::color(theme::colors().border), ImGui::GetStyle().FrameRounding);
   const float textY = pos.y + (h - ImGui::GetFontSize()) * 0.5f;
   const float padding = ImGui::GetStyle().FramePadding.x;
   draw->AddText({pos.x + padding, textY}, theme::color(theme::colors().textFaint), ICON_FA_MAGNIFYING_GLASS "   Search commands");
   const char* shortcut = "Ctrl+K";
   const float capWidth = ui::keycapWidth(shortcut);
   ImGui::SetCursorScreenPos({pos.x + width - capWidth - padding * 0.6f, textY - 1});
   ui::keycap(shortcut);
   ImGui::SetCursorScreenPos(pos);
   ImGui::Dummy({width, h});
   if (clicked)
   {
      editor.openCommandPalette();
   }
}
