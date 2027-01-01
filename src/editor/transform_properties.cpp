#include "editor/transform_properties.h"

#include <string>

#include <IconsFontAwesome6.h>

#include "core/transform_constraint_edits.h"
#include "editor/editor.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
constexpr float percent = 100.0f;
constexpr float degreeDragSpeed = 0.5f;
constexpr float pixelDragSpeed = 1.0f;
constexpr float scaleDragSpeed = 0.01f;

// A bone property in the words of the Properties panel.
const char* propertyLabel(BoneProperty property)
{
   switch (property)
   {
      case BoneProperty::Rotate:
         return "turn";
      case BoneProperty::X:
         return "move x";
      case BoneProperty::Y:
         return "move y";
      case BoneProperty::ScaleX:
         return "scale x";
      case BoneProperty::ScaleY:
         return "scale y";
      case BoneProperty::ShearY:
         return "shear";
   }
   return "";
}
}  // namespace

void TransformProperties::draw(Editor& editor)
{
   const int bone = editor.selectedBone();
   const int constraint = editor.selectedTransformConstraint();
   if ((bone < 0) || ((constraint < 0) && !editor.isRigMode()) || !ui::section("Copy transform"))
   {
      return;
   }
   if (constraint < 0)
   {
      drawStart(editor);
      return;
   }
   const TransformConstraintData& data = editor.rig().transformConstraints[constraint];
   ui::heading((editor.rig().bones[bone].name + " copies " + editor.rig().bones[data.target].name).c_str());
   if (ui::beginProperties("transformMixes", labelWidth))
   {
      drawMixes(editor, constraint);
      ui::endProperties();
   }
   if (!data.mappings.empty())
   {
      drawMappings(data);
   }
   else if (editor.isRigMode())
   {
      drawSettings(editor, constraint);
   }
   ImGui::Spacing();
}

// Which property drives which, for a constraint from Spine 4.3 that does more than copy.
void TransformProperties::drawMappings(const TransformConstraintData& data)
{
   for (const PropertyMapping& mapping : data.mappings)
   {
      ImGui::BulletText("%s drives %s", propertyLabel(mapping.from), propertyLabel(mapping.to));
   }
   ui::hint("Made in Spine 4.3. It plays and is saved as it is; only its strength changes here.");
}

// Rig mode, a bone that copies nothing yet: pick the bone it copies.
void TransformProperties::drawStart(Editor& editor)
{
   const Rig& rig = editor.rig();
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##copyFrom", ICON_FA_CLONE "  Copy the movement of ..."))
   {
      for (size_t b = 0; b < rig.bones.size(); ++b)
      {
         const int target = static_cast<int>(b);
         if (editor.canSelectedBoneCopy(target) && ImGui::Selectable(rig.bones[b].name.c_str()))
         {
            editor.copyTransformToSelectedBone(target);
         }
      }
      ImGui::EndCombo();
   }
   ui::tooltip("The selected bone follows another bone's turning, moving, scaling and shearing, like a sword in a hand");
   ImGui::Spacing();
}

// How much of each part of the target's transform the bone takes; keyed like a pose change.
void TransformProperties::drawMixes(Editor& editor, int constraint)
{
   TransformMix mix = editor.pose().transforms[constraint];
   struct MixRow
   {
      const char* label;
      double TransformMix::*value;
      const char* help;
   };
   const MixRow rows[]{
      {"turn", &TransformMix::rotate, "How much of the other bone's rotation it takes"},
      {"move x", &TransformMix::x, "How much of the other bone's position it takes, sideways"},
      {"move y", &TransformMix::y, "How much of the other bone's position it takes, up and down"},
      {"scale x", &TransformMix::scaleX, "How much of the other bone's length scale it takes"},
      {"scale y", &TransformMix::scaleY, "How much of the other bone's width scale it takes"},
      {"shear", &TransformMix::shearY, "How much of the other bone's shear it takes"},
   };
   for (const MixRow& row : rows)
   {
      ui::property(row.label, row.help);
      if (percentOnRelease((std::string("##") + row.label).c_str(), mix.*(row.value)))
      {
         editor.setTransformMix(constraint, mix);
      }
   }
}

// Rig mode: where the copying happens, the offsets, and stopping it.
void TransformProperties::drawSettings(Editor& editor, int constraint)
{
   TransformConstraintData data = editor.rig().transformConstraints[constraint];
   bool isChanged = false;
   bool isModeChanged = false;
   bool isActive = false;
   if (ui::beginProperties("transformSettings", labelWidth))
   {
      ui::property("in parent", "Copy the values relative to the parents instead of the placement on the stage");
      isModeChanged |= ImGui::Checkbox("##local", &data.isLocal);
      ui::property("add", "Add the other bone's transform to this bone's own instead of replacing it");
      isModeChanged |= ImGui::Checkbox("##relative", &data.isRelative);
      float rotation = static_cast<float>(data.offsetRotation);
      float offset[2] = {static_cast<float>(data.offset.x), static_cast<float>(data.offset.y)};
      float scale[2] = {static_cast<float>(data.offsetScale.x), static_cast<float>(data.offsetScale.y)};
      float shear = static_cast<float>(data.offsetShearY);
      ui::property("turn by", "Added to the copied rotation, in degrees");
      isChanged |= ImGui::DragFloat("##offsetRotation", &rotation, degreeDragSpeed, -360, 360, "%.1f\xc2\xb0");
      isActive |= ImGui::IsItemActive();
      ui::property("move by", "Added to the copied position, in the other bone's space");
      isChanged |= ImGui::DragFloat2("##offset", offset, pixelDragSpeed, -2000, 2000, "%.0f");
      isActive |= ImGui::IsItemActive();
      ui::property("scale by", "Added to the copied scale");
      isChanged |= ImGui::DragFloat2("##offsetScale", scale, scaleDragSpeed, -4, 4, "%.2f");
      isActive |= ImGui::IsItemActive();
      ui::property("shear by", "Added to the copied shear, in degrees");
      isChanged |= ImGui::DragFloat("##offsetShear", &shear, degreeDragSpeed, -89, 89, "%.1f\xc2\xb0");
      isActive |= ImGui::IsItemActive();
      ui::endProperties();
      if (isChanged && !isModeChanged)
      {
         data.offsetRotation = rotation;
         data.offset = {offset[0], offset[1]};
         data.offsetScale = {scale[0], scale[1]};
         data.offsetShearY = shear;
      }
   }
   if (isModeChanged)
   {
      // A new mode would make the bone jump; new offsets keep it where it is.
      keepInPlace(data, editor.rig());
      editor.setTransformConstraint(constraint, data);
   }
   else if (isChanged)
   {
      // One undo step per drag or typed value, recorded before its first change.
      if (!_isDragging)
      {
         editor.beginEdit("change copied transform");
         _isDragging = true;
      }
      editor.changeRig([&] { editor.project().spine.rig.transformConstraints[constraint] = data; });
   }
   if (!isActive)
   {
      _isDragging = false;
   }
   if (ImGui::Button(ICON_FA_LOCATION_CROSSHAIRS "  Keep in place"))
   {
      keepInPlace(data, editor.rig());
      editor.setTransformConstraint(constraint, data);
   }
   ui::tooltip("Sets the offsets so the bone stays where it is in the setup pose");
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_LINK_SLASH "  Stop copying"))
   {
      editor.stopCopyingTransform(constraint);
   }
   ui::tooltip("The bone moves on its own again");
}

bool TransformProperties::percentOnRelease(const char* id, double& value)
{
   const ImGuiID key = ImGui::GetID(id);
   float shown = (_draggedSlider == key) ? _draggedValue : static_cast<float>(value * percent);
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::SliderFloat(id, &shown, 0.0f, percent, "%.0f%%");
   if (ImGui::IsItemActive())
   {
      _draggedSlider = key;
      _draggedValue = shown;
      return false;
   }
   if (_draggedSlider != key)
   {
      return false;
   }
   _draggedSlider = 0;
   const bool isChanged = ImGui::IsItemDeactivatedAfterEdit();
   if (isChanged)
   {
      value = shown / percent;
   }
   return isChanged;
}
