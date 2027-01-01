#include "editor/slider_properties.h"

#include <algorithm>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "core/slider_edits.h"
#include "editor/editor.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
constexpr float percent = 100.0f;

struct PropertyChoice
{
   BoneProperty property;
   const char* label;
};

constexpr PropertyChoice propertyChoices[]{
   {BoneProperty::Rotate, "turning"},
   {BoneProperty::X, "moving sideways"},
   {BoneProperty::Y, "moving up and down"},
   {BoneProperty::ScaleX, "getting longer"},
   {BoneProperty::ScaleY, "getting wider"},
   {BoneProperty::ShearY, "shearing"},
};

const char* labelOf(BoneProperty property)
{
   const auto* const it = std::ranges::find(propertyChoices, property, &PropertyChoice::property);
   return (it == std::end(propertyChoices)) ? "" : it->label;
}
}  // namespace

void SliderProperties::draw(Editor& editor)
{
   if (!editor.hasProject() || (editor.rig().sliders.empty() && !editor.isRigMode()) || !ui::section("Sliders"))
   {
      return;
   }
   for (int slider = 0; slider < static_cast<int>(editor.rig().sliders.size()); ++slider)
   {
      ImGui::PushID(slider);
      ui::heading(editor.rig().sliders[slider].name.c_str());
      drawValue(editor, slider);
      if (editor.isRigMode())
      {
         drawSettings(editor, slider);
         ImGui::Spacing();
         if (ImGui::Button(ICON_FA_TRASH "  Delete slider"))
         {
            editor.deleteSlider(slider);
            ImGui::PopID();
            break;
         }
         ui::tooltip("The animation it plays stays");
      }
      ImGui::PopID();
   }
   if (editor.isRigMode())
   {
      drawStart(editor);
   }
   ImGui::Spacing();
}

// Rig mode: pick the animation a new slider plays.
void SliderProperties::drawStart(Editor& editor)
{
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##addSlider", ICON_FA_SLIDERS "  Add a slider that plays ..."))
   {
      for (const Animation& animation : editor.project().spine.animations)
      {
         if (ImGui::Selectable(animation.name.c_str()))
         {
            editor.addSliderFor(animation.name);
            break;
         }
      }
      ImGui::EndCombo();
   }
   ui::tooltip("A dial for an animation, on top of whatever else plays: open a flower, turn a head, blink");
}

// Where it stands and how much of it shows; keyed like a pose change.
void SliderProperties::drawValue(Editor& editor, int slider)
{
   const SliderConstraintData& data = editor.rig().sliders[slider];
   SliderValue value = editor.pose().sliders[slider];
   bool isActive = false;
   bool isChanged = false;
   if (ui::beginProperties("sliderValue", labelWidth))
   {
      if (data.isDrivenByBone())
      {
         ui::property("frame", "The frame of its animation it shows");
         ImGui::TextDisabled("%s", ("set by " + editor.rig().bones[data.source].name + " " + labelOf(data.property)).c_str());
      }
      else
      {
         ui::property("frame", "The frame of its animation it shows");
         float frame = static_cast<float>(value.frame);
         ImGui::SetNextItemWidth(-FLT_MIN);
         const bool isMoved = ImGui::SliderFloat("##frame", &frame, 0, static_cast<float>(std::max(1, data.played.lastKeyFrame())), "%.1f");
         isActive |= ImGui::IsItemActive();
         isChanged |= isMoved;
         value.frame = isMoved ? frame : value.frame;
      }
      ui::property("amount", "How much of its animation shows");
      float amount = static_cast<float>(value.mix * percent);
      ImGui::SetNextItemWidth(-FLT_MIN);
      const bool isMoved = ImGui::SliderFloat("##amount", &amount, 0, percent, "%.0f%%");
      isActive |= ImGui::IsItemActive();
      isChanged |= isMoved;
      value.mix = isMoved ? (amount / percent) : value.mix;
      ui::endProperties();
   }
   if (isChanged && (_draggedSlider == slider))
   {
      editor.dragSlider(slider, value);
   }
   else if (isChanged)
   {
      editor.setSliderValue(slider, value);
      _draggedSlider = slider;
   }
   if (!isActive && (_draggedSlider == slider))
   {
      _draggedSlider = -1;
   }
}

// Rig mode: what drives it, and how it plays.
void SliderProperties::drawSettings(Editor& editor, int slider)
{
   SliderConstraintData data = editor.rig().sliders[slider];
   bool isChanged = false;
   if (!ui::beginProperties("sliderSettings", labelWidth))
   {
      return;
   }
   ui::property("driven by", "A bone that sets the frame, or nothing: then you set or key it");
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##source", data.isDrivenByBone() ? editor.rig().bones[data.source].name.c_str() : "Nothing"))
   {
      if (ImGui::Selectable("Nothing", !data.isDrivenByBone()))
      {
         driveSlider(data, editor.rig(), -1, data.property);
         isChanged = true;
      }
      for (size_t bone = 0; bone < editor.rig().bones.size(); ++bone)
      {
         if (ImGui::Selectable(editor.rig().bones[bone].name.c_str(), data.source == static_cast<int>(bone)))
         {
            driveSlider(data, editor.rig(), static_cast<int>(bone), data.property);
            isChanged = true;
         }
      }
      ImGui::EndCombo();
   }
   if (data.isDrivenByBone())
   {
      ui::property("by its", "Which change of the bone moves the slider");
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::BeginCombo("##property", labelOf(data.property)))
      {
         for (const PropertyChoice& choice : propertyChoices)
         {
            if (ImGui::Selectable(choice.label, choice.property == data.property))
            {
               driveSlider(data, editor.rig(), data.source, choice.property);
               isChanged = true;
            }
         }
         ImGui::EndCombo();
      }
   }
   ui::property("add", "Add the animation's movement to the pose instead of replacing it");
   isChanged |= ImGui::Checkbox("##additive", &data.isAdditive);
   ui::property("loop", "Start over past the last frame");
   isChanged |= ImGui::Checkbox("##loop", &data.isLooped);
   ui::endProperties();
   if (isChanged)
   {
      editor.setSlider(slider, data);
   }
   else if (data.isDrivenByBone())
   {
      drawRange(editor, slider);
   }
}

// From which value of the bone to which one the whole animation runs.
void SliderProperties::drawRange(Editor& editor, int slider)
{
   SliderConstraintData data = editor.rig().sliders[slider];
   const double length = std::max(1, data.played.lastKeyFrame());
   const double perUnit = (data.framesPerUnit == 0) ? 1 : data.framesPerUnit;
   const double first = data.from - (data.to / perUnit);
   float range[2] = {static_cast<float>(first), static_cast<float>(first + (length / perUnit))};
   const bool isScale = (data.property == BoneProperty::ScaleX) || (data.property == BoneProperty::ScaleY);
   if (!ui::beginProperties("sliderRange", labelWidth))
   {
      return;
   }
   ui::property("from, to", "The bone's values on the first and on the last frame");
   ImGui::SetNextItemWidth(-FLT_MIN);
   const bool isChanged = ImGui::DragFloat2("##range", range, isScale ? 0.01f : 0.5f, 0, 0, isScale ? "%.2f" : "%.0f");
   const bool isActive = ImGui::IsItemActive();
   ui::endProperties();
   if (isChanged && (range[0] != range[1]))
   {
      if (!_isRangeHeld)
      {
         editor.beginEdit("change slider");
         _isRangeHeld = true;
      }
      data.from = range[0];
      data.to = 0;
      data.framesPerUnit = length / (range[1] - range[0]);
      editor.changeRig([&] { editor.project().spine.rig.sliders[slider] = data; });
   }
   if (!isActive)
   {
      _isRangeHeld = false;
   }
}
