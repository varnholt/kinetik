#include "editor/inspector_panel.h"

#include <string>

#include "core/cycle_tools.h"
#include "editor/editor.h"
#include "exporters/export_all.h"

namespace
{
void inputText(const char* label, std::string& value)
{
   char buffer[512];
   std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
   if (ImGui::InputText(label, buffer, sizeof(buffer)))
   {
      value = buffer;
   }
}
}  // namespace

void InspectorPanel::draw(Editor& editor)
{
   ImGui::Begin("Inspector");
   const Rig& rig = editor.rig();
   const int bone = editor.selectedBone();
   if (bone >= 0)
   {
      ImGui::SeparatorText(rig.bones[bone].name.c_str());
      BoneLocal local = editor.pose().bones[bone];
      const BoneData& setup = rig.bones[bone];
      bool changed = false;
      float rotation = static_cast<float>(local.rotation - setup.rotation);
      float position[2] = {static_cast<float>(local.position.x - setup.position.x), static_cast<float>(local.position.y - setup.position.y)};
      float scale[2] = {static_cast<float>(local.scale.x), static_cast<float>(local.scale.y)};
      const bool begun = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Enter);
      changed |= ImGui::DragFloat("Rotation", &rotation, 0.5f, -360, 360, "%.1f deg");
      changed |= ImGui::DragFloat2("Offset", position, 1.0f, -2000, 2000, "%.0f");
      changed |= ImGui::DragFloat2("Scale", scale, 0.01f, -4, 4, "%.2f");
      ImGui::TextDisabled("Values relative to the setup pose; offset in art pixels (%d = one sprite pixel).", editor.project().settings.pixel.scale);
      if (changed)
      {
         if (begun || ImGui::IsItemActivated())
         {
            editor.beginEdit("edit " + setup.name);
         }
         Pose pose = editor.pose();
         pose.bones[bone].rotation = setup.rotation + rotation;
         pose.bones[bone].position = setup.position + Vec2{position[0], position[1]};
         pose.bones[bone].scale = {scale[0], scale[1]};
         editor.applyPose(pose, {bone});
      }
      if (ImGui::Button("Reset to setup"))
      {
         editor.beginEdit("reset " + setup.name);
         Pose pose = editor.pose();
         pose.bones[bone] = {setup.position, setup.rotation, setup.scale};
         editor.applyPose(pose, {bone});
      }
   }
   else
   {
      ImGui::TextDisabled("Click a bone in the Puppet view to select it.");
   }

   ImGui::SeparatorText("Swaps (per frame)");
   const Pose& pose = editor.pose();
   for (size_t s = 0; s < rig.slots.size(); ++s)
   {
      const SlotData& slot = rig.slots[s];
      if (slot.attachments.size() < 2)
      {
         continue;
      }
      const std::string current = pose.attachments[s].value_or("(hidden)");
      if (ImGui::BeginCombo(slot.name.c_str(), current.c_str()))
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
   }

   ImGui::SeparatorText("IK (per frame)");
   for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
   {
      IkValue value = pose.ik[i];
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Checkbox("##bend", &value.bendPositive))
      {
         editor.setIkValue(static_cast<int>(i), value);
      }
      ImGui::SetItemTooltip("Bend direction: flip it if an elbow or knee bends the wrong way.");
      ImGui::SameLine();
      float mix = static_cast<float>(value.mix);
      ImGui::SetNextItemWidth(100);
      if (ImGui::SliderFloat(rig.ikConstraints[i].name.c_str(), &mix, 0, 1, "mix %.2f") && ImGui::IsItemDeactivatedAfterEdit())
      {
         value.mix = mix;
         editor.setIkValue(static_cast<int>(i), value);
      }
      ImGui::PopID();
   }
   ImGui::End();
}

void PoseLibraryPanel::draw(Editor& editor)
{
   ImGui::Begin("Pose library");
   ImGui::InputText("##name", _name, sizeof(_name));
   ImGui::SameLine();
   if (ImGui::Button("Save current pose"))
   {
      const Pose current = editor.pose();
      const std::string name = _name;
      editor.edit("save pose", [&] { editor.project().poses.push_back({name, current}); });
   }
   ImGui::TextDisabled("Click: key the pose on this frame. Alt+click: blend halfway towards it.");
   auto& poses = editor.project().poses;
   for (size_t i = 0; i < poses.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(poses[i].name.c_str(), false, ImGuiSelectableFlags_AllowOverlap, {ImGui::GetContentRegionAvail().x - 30, 0}) &&
          (editor.animation() != nullptr))
      {
         const bool blend = ImGui::GetIO().KeyAlt;
         const Pose target = blend ? blendPoses(editor.pose(), poses[i].pose, 0.5) : poses[i].pose;
         editor.edit(blend ? "blend pose" : "apply pose", [&] { keyPose(editor.rig(), *editor.animation(), editor.frame(), target, KeyScope::Everything); });
      }
      ImGui::SameLine();
      if (ImGui::SmallButton("x"))
      {
         editor.edit("delete pose", [&] { poses.erase(poses.begin() + static_cast<long>(i)); });
         ImGui::PopID();
         break;
      }
      ImGui::PopID();
   }
   ImGui::End();
}

void ExportPanel::setLastReport(const ExportReport& report)
{
   _written = static_cast<int>(report.written.size());
   _lastError = report.errors.empty() ? std::string() : report.errors.front();
}

void ExportPanel::draw(Editor& editor)
{
   ImGui::Begin("Export");
   ProjectSettings& s = editor.project().settings;
   ExportSettings& e = s.exports;
   inputText("Folder", e.folder);
   inputText("Sheet name", e.sheetName);
   inputText("Name prefix", e.namePrefix);
   ImGui::SetItemTooltip("Animation names in the engine file are <prefix><animation>_r / _l, e.g. player_walk_r.");
   inputText("Engine texture", e.engineTexture);
   ImGui::SetItemTooltip("The texture path written into the engine's animation JSON.");
   ImGui::Checkbox("Both directions (_r and mirrored _l)", &e.bothDirections);
   ImGui::Checkbox("Merge repeated frames into longer ones", &e.mergeIdenticalFrames);
   ImGui::SeparatorText("Files");
   ImGui::Checkbox("Engine spriteset (sheet + animations JSON)", &e.engineSpriteset);
   ImGui::Checkbox("Aseprite / TexturePacker JSON", &e.asepriteSheet);
   ImGui::Checkbox("GIF per animation", &e.gifs);
   ImGui::SameLine();
   ImGui::SetNextItemWidth(80);
   ImGui::SliderInt("scale", &e.gifScale, 1, 8);
   ImGui::Checkbox("Sprite PNG per frame", &e.spriteFrames);
   ImGui::Checkbox("Large-art PNG per frame", &e.largeFrames);
   if (ImGui::Button("Export all animations (Ctrl+E)", {-1, 0}))
   {
      editor.exportAll();
   }
   if (_written >= 0)
   {
      ImGui::TextWrapped("Last export: %d files to %s", _written, editor.project().resolve(e.folder).string().c_str());
   }
   if (!_lastError.empty())
   {
      ImGui::TextColored({1, 0.4f, 0.4f, 1}, "%s", _lastError.c_str());
   }

   ImGui::SeparatorText("Reference (the game's own frames)");
   inputText("Sheet PNG", s.reference.sheet);
   inputText("Animations JSON", s.reference.animations);
   if (ImGui::Button("Load reference"))
   {
      editor.reloadReference();
   }
   ImGui::SeparatorText("Pixel conversion");
   float share = static_cast<float>(s.pixel.shrink.innerLineShare);
   if (ImGui::SliderFloat("Inner line share", &share, 0.0f, 1.0f, "%.2f"))
   {
      s.pixel.shrink.innerLineShare = share;
      editor.documentChanged();
   }
   ImGui::SetItemTooltip("How much of a sprite pixel must be covered by the art's black lines to keep a dark line inside the figure.");
   if (ImGui::Checkbox("Outline", &s.pixel.shrink.drawOutline))
   {
      editor.documentChanged();
   }
   ImGui::End();
}
