#include "editor/sway_properties.h"

#include <string>

#include <IconsFontAwesome6.h>

#include "core/physics.h"
#include "core/sway.h"
#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;

// A style button, drawn in the accent colour while the strand has that style.
bool styleButton(const char* label, bool isCurrent)
{
   return isCurrent ? ui::primaryButton(label) : ImGui::Button(label);
}

// Keeps a row of buttons inside the panel: the next one goes on this row if it fits.
void placeNextButton(const char* label, bool isFirst)
{
   if (isFirst)
   {
      return;
   }
   const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
   const float right = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width;
   if (right <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x)
   {
      ImGui::SameLine();
   }
}
// The slider's end words inside its frame, dim, so the slider reads without numbers.
void drawEndWords(const SwaySlider& slider)
{
   const ImVec2 min = ImGui::GetItemRectMin();
   const ImVec2 max = ImGui::GetItemRectMax();
   const float padding = ImGui::GetStyle().FramePadding.x;
   const float y = min.y + (max.y - min.y - ImGui::GetTextLineHeight()) * 0.5f;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImU32 color = theme::color(theme::colors().textDim);
   draw->AddText({min.x + padding, y}, color, slider.leastWord);
   draw->AddText({max.x - padding - ImGui::CalcTextSize(slider.mostWord).x, y}, color, slider.mostWord);
}
}  // namespace

void SwayProperties::draw(Editor& editor)
{
   const int bone = editor.selectedBone();
   if ((bone < 0) || !ui::section("Sway"))
   {
      return;
   }
   // Only a bone that sways itself shows the controls; they tune it and the bones below it.
   if (editor.rig().physicsConstraintOn(bone) < 0)
   {
      drawStart(editor, bone);
      drawStrandsBelow(editor, bone);
      return;
   }
   drawStyles(editor, bone);
   drawSliders(editor, bone);
   drawActions(editor);
}

void SwayProperties::drawStart(Editor& editor, int bone)
{
   if (swayableBones(editor.rig(), bone).empty())
   {
      ui::hint("The root bone and bones that IK moves cannot sway.");
      return;
   }
   ui::hint("Hair, cloth, tails, ears: this bone and the ones below it swing behind the movement and settle by themselves.");
   if (ui::primaryButton(ICON_FA_WIND "  Sway"))
   {
      editor.runCommand(swayCommand::add);
   }
   guide_marks::item("sway:start");
   ImGui::Spacing();
}

void SwayProperties::drawStrandsBelow(Editor& editor, int bone)
{
   const Rig& rig = editor.rig();
   const std::vector<int> strands = swayingStrandsBelow(rig, bone);
   if (strands.empty())
   {
      return;
   }
   ui::hint("Swaying below this bone; pick one to tune or stop it:");
   ImGui::BeginGroup();
   for (size_t i = 0; i < strands.size(); ++i)
   {
      const std::string label = std::string(ICON_FA_WIND "  ") + rig.bones[strands[i]].name;
      placeNextButton(label.c_str(), i == 0);
      if (ImGui::Button(label.c_str()))
      {
         editor.selectBone(strands[i]);
      }
      ui::tooltip("Select this strand");
   }
   ImGui::EndGroup();
   guide_marks::item("sway:strands");
   ImGui::Spacing();
}

void SwayProperties::drawStyles(Editor& editor, int bone)
{
   const Rig& rig = editor.rig();
   const PhysicsConstraintData& strand = rig.physicsConstraints[swayConstraintsFrom(rig, bone).front()];
   const int current = styleOf(strand);
   const std::vector<SwayStyle>& styles = swayStyles();
   ImGui::BeginGroup();
   for (size_t i = 0; i < styles.size(); ++i)
   {
      placeNextButton(styles[i].label, i == 0);
      if (styleButton(styles[i].label, static_cast<int>(i) == current))
      {
         editor.edit(std::string("sway like ") + styles[i].label, [&] { applySwayStyle(editor.project().spine.rig, bone, styles[i]); });
      }
      ui::tooltip(styles[i].tip);
   }
   ImGui::EndGroup();
   guide_marks::item("sway:styles");
   ImGui::Spacing();
}

void SwayProperties::drawSliders(Editor& editor, int bone)
{
   if (!ui::beginProperties("sway", labelWidth))
   {
      return;
   }
   Rig& rig = editor.project().spine.rig;
   const std::vector<int> strand = swayConstraintsFrom(rig, bone);
   bool isAnyActive = false;
   for (const SwaySlider& slider : swaySliders())
   {
      ui::property(slider.label, slider.tip);
      float position = static_cast<float>(feelPosition(rig.physicsConstraints[strand.front()].setup, slider.feel));
      ImGui::SetNextItemWidth(-FLT_MIN);
      const bool changed = ImGui::SliderFloat((std::string("##") + slider.label).c_str(), &position, 0, 1, "");
      drawEndWords(slider);
      isAnyActive |= ImGui::IsItemActive();
      if (ImGui::IsItemActivated() && !_isDragging)
      {
         // One undo step per drag; the sway follows the slider while it moves.
         editor.beginEdit(std::string("sway ") + slider.label);
         _isDragging = true;
      }
      if (changed)
      {
         for (int constraint : strand)
         {
            setFeel(rig.physicsConstraints[constraint].setup, slider.feel, position);
         }
         editor.documentChanged();
      }
   }
   _isDragging = _isDragging && isAnyActive;
   ui::endProperties();
}

void SwayProperties::drawActions(Editor& editor)
{
   const Animation* animation = editor.animation();
   if (animation == nullptr)
   {
      ui::hint("It sways while an animation plays; the setup pose stays still.");
   }
   else if (hasSway(editor.rig(), *animation))
   {
      if (ImGui::Button(ICON_FA_KEY "  Bake to keys"))
      {
         editor.runCommand(swayCommand::bake);
      }
      ui::tooltip("Turns this animation's sway into keys you can edit; the physics is then off in this animation");
      ImGui::SameLine();
   }
   else
   {
      ui::hint("The sway is baked into keys in this animation.");
   }
   if (ui::iconButton(ICON_FA_TRASH, "Stop sway (this bone and the bones below it)"))
   {
      editor.runCommand(swayCommand::remove);
   }
   ImGui::Spacing();
}
