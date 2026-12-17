#include "editor/properties_panel.h"

#include <string>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
}  // namespace

void PropertiesPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   drawBone(editor);
   drawAttachments(editor);
   drawIk(editor);
   ImGui::End();
}

void PropertiesPanel::drawBone(Editor& editor)
{
   const int bone = editor.selectedBone();
   const Rig& rig = editor.rig();
   const std::string title = (bone >= 0) ? std::string("Bone  ") + rig.bones[bone].name + "###bone" : std::string("Bone###bone");
   if (!ui::section(title.c_str()))
   {
      return;
   }
   if (bone < 0)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::textFaint);
      ImGui::TextUnformatted(ICON_FA_ARROW_POINTER "  Select a bone on the stage");
      ImGui::PopStyleColor();
      ImGui::Spacing();
      return;
   }
   const BoneData& setup = rig.bones[bone];
   const BoneLocal local = editor.pose().bones[bone];
   float rotation = static_cast<float>(local.rotation - setup.rotation);
   float position[2] = {static_cast<float>(local.position.x - setup.position.x), static_cast<float>(local.position.y - setup.position.y)};
   float scale[2] = {static_cast<float>(local.scale.x), static_cast<float>(local.scale.y)};
   bool changed = false;
   bool active = false;
   if (ui::beginProperties("bone", labelWidth))
   {
      const std::string offsetHelp = "Offset from the setup pose, in art pixels (" + std::to_string(editor.project().settings.pixel.scale) +
                                     " art pixels = one sprite pixel).";
      ui::property("Rotation", "Rotation relative to the setup pose. Drag, or double-click to type.");
      changed |= ImGui::DragFloat("##rotation", &rotation, 0.5f, -360, 360, "%.1f\xc2\xb0");
      active |= ImGui::IsItemActive();
      ui::property("Offset", offsetHelp.c_str());
      changed |= ImGui::DragFloat2("##offset", position, 1.0f, -2000, 2000, "%.0f");
      active |= ImGui::IsItemActive();
      ui::property("Scale");
      changed |= ImGui::DragFloat2("##scale", scale, 0.01f, -4, 4, "%.2f");
      active |= ImGui::IsItemActive();
      ui::endProperties();
   }
   if (changed)
   {
      // One undo step per drag or typed value, recorded before its first change.
      if (!_editing)
      {
         editor.beginEdit("edit " + setup.name);
         _editing = true;
      }
      Pose pose = editor.pose();
      pose.bones[bone].rotation = setup.rotation + rotation;
      pose.bones[bone].position = setup.position + Vec2{position[0], position[1]};
      pose.bones[bone].scale = {scale[0], scale[1]};
      editor.applyPose(pose, {bone});
   }
   if (!active)
   {
      _editing = false;
   }
   if (ImGui::Button(ICON_FA_ROTATE_LEFT "  Reset to setup pose"))
   {
      editor.beginEdit("reset " + setup.name);
      Pose pose = editor.pose();
      pose.bones[bone] = {setup.position, setup.rotation, setup.scale};
      editor.applyPose(pose, {bone});
   }
   ui::tooltip("Puts this bone back where the rig has it, on this frame");
   ImGui::Spacing();
}

void PropertiesPanel::drawAttachments(Editor& editor)
{
   if (!ui::section("Attachments"))
   {
      return;
   }
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   bool any = false;
   if (ui::beginProperties("attachments", labelWidth))
   {
      for (size_t s = 0; s < rig.slots.size(); ++s)
      {
         const SlotData& slot = rig.slots[s];
         if (slot.attachments.size() < 2)
         {
            continue;
         }
         any = true;
         ImGui::PushID(static_cast<int>(s));
         ui::property(slot.name.c_str(), "The image shown in this slot on this frame (keyed as a swap)");
         const std::string current = pose.attachments[s].value_or("(hidden)");
         if (ImGui::BeginCombo("##attachment", current.c_str()))
         {
            for (const RegionAttachment& attachment : slot.attachments)
            {
               if (ImGui::Selectable(attachment.name.c_str(), attachment.name == current))
               {
                  editor.setAttachment(static_cast<int>(s), attachment.name);
               }
            }
            if (ImGui::Selectable("(hidden)"))
            {
               editor.setAttachment(static_cast<int>(s), std::nullopt);
            }
            ImGui::EndCombo();
         }
         ImGui::PopID();
      }
      ui::endProperties();
   }
   if (!any)
   {
      ui::hint("No slot has more than one image to swap.");
   }
   ImGui::Spacing();
}

void PropertiesPanel::drawIk(Editor& editor)
{
   const Rig& rig = editor.rig();
   if (rig.ikConstraints.empty() || !ui::section("Inverse kinematics"))
   {
      return;
   }
   const Pose& pose = editor.pose();
   if (!ui::beginProperties("ik", labelWidth))
   {
      return;
   }
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      IkValue value = pose.ik[i];
      ImGui::PushID(static_cast<int>(i));
      ui::property(rig.ikConstraints[i].name.c_str());
      if (ImGui::Checkbox("##bend", &value.bendPositive))
      {
         editor.setIkValue(static_cast<int>(i), value);
      }
      ui::tooltip("Bend direction: flip it if an elbow or knee bends the wrong way.");
      ImGui::SameLine();
      float mix = static_cast<float>(value.mix);
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::SliderFloat("##mix", &mix, 0, 1, "mix %.2f") && ImGui::IsItemDeactivatedAfterEdit())
      {
         value.mix = mix;
         editor.setIkValue(static_cast<int>(i), value);
      }
      ui::tooltip("How strongly the IK pulls the limb to its target (1: fully)");
      ImGui::PopID();
   }
   ui::endProperties();
}
