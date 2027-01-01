#include "editor/properties_panel.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "core/bone_transform.h"
#include "core/sequence_building.h"
#include "core/slot_edits.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
constexpr float maxSoftness = 100.0f;  // pixels of the large art; more is rarely useful
constexpr float maxShear = 89.0f;      // degrees; at 90 the bone's axes fold onto each other

// What each transform mode means to an artist: what the bone takes from its parent besides the position.
const char* inheritLabel(TransformMode mode)
{
   switch (mode)
   {
      case TransformMode::OnlyTranslation:
         return "Position only";
      case TransformMode::NoRotationOrReflection:
         return "No rotation";
      case TransformMode::NoScale:
         return "No scale";
      case TransformMode::NoScaleOrReflection:
         return "No scale, no mirroring";
      case TransformMode::Normal:
         break;
   }
   return "Everything";
}

const char* inheritHelp(TransformMode mode)
{
   switch (mode)
   {
      case TransformMode::OnlyTranslation:
         return "Moves with its parent but keeps its own rotation and size, like a head that stays upright";
      case TransformMode::NoRotationOrReflection:
         return "Moves and grows with its parent but does not turn or flip with it";
      case TransformMode::NoScale:
         return "Moves, turns and flips with its parent but keeps its size, like a boot under a squashed shin";
      case TransformMode::NoScaleOrReflection:
         return "Moves and turns with its parent but keeps its size and is never flipped";
      case TransformMode::Normal:
         break;
   }
   return "Moves, turns, grows and flips with its parent";
}
constexpr const char* hiddenLabel = "(hidden)";

// What each width mode does, in the order of the enum.
struct WidthChoice
{
   WidthMode mode;
   const char* label;
   const char* help;
};

constexpr std::array<WidthChoice, 3> widthChoices{{
   {WidthMode::Keep, "Stays", "Only the length changes"},
   {WidthMode::Uniform, "Follows the length", "Longer is wider too, the limb keeps its shape"},
   {WidthMode::Volume, "Keeps the volume", "Longer is thinner, shorter is wider, like rubber. Games need Spine 4.3 for it"},
}};

// A dropdown of the width modes; gives the one picked.
std::optional<WidthMode> widthCombo(const char* id, WidthMode current)
{
   std::optional<WidthMode> picked;
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo(id, widthChoices[static_cast<size_t>(current)].label))
   {
      for (const WidthChoice& choice : widthChoices)
      {
         if (ImGui::Selectable(choice.label, choice.mode == current))
         {
            picked = choice.mode;
         }
         ui::tooltip(choice.help);
      }
      ImGui::EndCombo();
   }
   return picked;
}
}  // namespace

void PropertiesPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   drawBone(editor);
   _paths.draw(editor);
   _transforms.draw(editor);
   _sliders.draw(editor);
   _sway.draw(editor);
   _slots.drawColors(editor);
   drawAttachments(editor);
   _slots.drawHitboxes(editor);
   _slots.drawMasks(editor);
   _slots.drawDrawOrder(editor);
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
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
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
   float shear[2] = {static_cast<float>(local.shear.x), static_cast<float>(local.shear.y)};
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
      ui::property("Shear", "Leans the bone's length (x) and width (y) over, in degrees, as Spine's shear");
      changed |= ImGui::DragFloat2("##shear", shear, 0.5f, -maxShear, maxShear, "%.1f\xc2\xb0");
      active |= ImGui::IsItemActive();
      if (setup.parent >= 0)
      {
         drawInherit(editor, bone);
      }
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
      pose.bones[bone].shear = {shear[0], shear[1]};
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
      pose.bones[bone] = setupLocal(setup);
      editor.applyPose(pose, {bone});
   }
   ui::tooltip("Puts this bone back where the rig has it, on this frame");
   ImGui::Spacing();
}

// What the bone takes from its parent: a rig setting, the same on every frame.
void PropertiesPanel::drawInherit(Editor& editor, int bone)
{
   const TransformMode current = editor.rig().bones[bone].transform;
   ui::property("Inherits", "What this bone takes from its parent besides the position (the same on every frame)");
   if (ImGui::BeginCombo("##inherit", inheritLabel(current)))
   {
      for (TransformMode mode : allTransformModes)
      {
         if (ImGui::Selectable(inheritLabel(mode), mode == current) && (mode != current))
         {
            editor.setBoneTransformMode(bone, mode);
         }
         ui::tooltip(inheritHelp(mode));
      }
      ImGui::EndCombo();
   }
   ui::tooltip(inheritHelp(current));
}

void PropertiesPanel::drawAttachments(Editor& editor)
{
   if (!ui::section("Attachments"))
   {
      return;
   }
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const Animation* a = editor.animation();
   const std::vector<int> slots = slotsToKeyAttachments(rig, editor.selectedBone());
   if (!slots.empty() && ui::beginProperties("attachments", labelWidth))
   {
      for (int s : slots)
      {
         ImGui::PushID(s);
         ui::property(rig.slots[s].name.c_str(), "The image this slot shows on this frame, or none (keyed)");
         if (a != nullptr)
         {
            ui::keyMarker(hasKeyOn(a->attachments, s, editor.frame()));
         }
         const std::string current = pose.attachments[s].value_or(hiddenLabel);
         ImGui::SetNextItemWidth(-FLT_MIN);
         if (ImGui::BeginCombo("##attachment", current.c_str()))
         {
            for (const std::string& name : rig.attachmentNames(s))
            {
               if (ImGui::Selectable(name.c_str(), name == current))
               {
                  editor.setAttachment(s, name);
               }
            }
            if (ImGui::Selectable(hiddenLabel, !pose.attachments[s].has_value()))
            {
               editor.setAttachment(s, std::nullopt);
            }
            ImGui::EndCombo();
         }
         drawSequence(editor, s);
         if (drawMakeSequence(editor, s))
         {
            ImGui::PopID();
            break;  // the pictures listed are gone
         }
         ImGui::PopID();
      }
      ui::endProperties();
   }
   if (slots.empty())
   {
      ui::hint("Select a bone to show or hide its parts on this frame.");
   }
   ImGui::Spacing();
}

// A picture that plays a list of images: which image shows, and while animating how it plays on.
void PropertiesPanel::drawSequence(Editor& editor, int slot)
{
   const RegionAttachment* sequence = editor.shownSequence(slot);
   if (sequence == nullptr)
   {
      return;
   }
   SequenceKey key = editor.currentSequenceKey(slot);
   const bool isAnimating = editor.animation() != nullptr;
   ui::property("image", isAnimating ? "The image of the sequence shown from this frame on (keyed)" : "The image shown without animation");
   int number = key.index + 1;
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::SliderInt("##sequenceImage", &number, 1, sequence->sequence->count, "%d"))
   {
      key.index = number - 1;
      editor.setSequenceKey(slot, key);
   }
   // Without an animation, how the images play is set for all of them at once.
   const std::optional<SequenceKey> start = isAnimating ? std::nullopt : editor.sequenceStart(slot);
   if (!isAnimating && editor.project().spine.animations.empty())
   {
      return;
   }
   if (!isAnimating)
   {
      key = start.value_or(SequenceKey{SequenceMode::Hold, key.index, 1});
   }
   const auto setKey = [&] { isAnimating ? editor.setSequenceKey(slot, key) : editor.setSequenceStart(slot, key); };
   static constexpr std::array<const char*, sequenceModes.size()> modeLabels{
      "Hold", "Play once", "Loop", "Ping-pong", "Play once backwards", "Loop backwards", "Ping-pong backwards"
   };
   ui::property(
      "plays",
      isAnimating ? "How the images go on from this key: hold the image, or play through them"
                  : "How the images play in every animation, from its first frame on. Open an animation to change it there only"
   );
   int mode = static_cast<int>(key.mode);
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::Combo("##sequenceMode", &mode, modeLabels.data(), static_cast<int>(modeLabels.size())))
   {
      key.mode = sequenceModes[static_cast<size_t>(mode)];
      key.index = (isAnimating || (key.mode == SequenceMode::Hold)) ? key.index : 0;  // play from the first image on
      setKey();
   }
   if (key.mode == SequenceMode::Hold)
   {
      return;
   }
   ui::property("frames each", "How many animation frames each image shows while playing");
   float delay = static_cast<float>(key.delay);
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::InputFloat("##sequenceDelay", &delay, 0.5f, 1.0f, "%.1f", ImGuiInputTextFlags_EnterReturnsTrue))
   {
      key.delay = std::max(0.1f, delay);
      setKey();
   }
}

// Numbered pictures (flame_01, flame_02, ...) can play as one. True when they were made one.
bool PropertiesPanel::drawMakeSequence(Editor& editor, int slot)
{
   const std::vector<std::string> pictures = numberedPictures(editor.rig(), slot);
   if (pictures.empty())
   {
      return false;
   }
   ui::property("sequence", "Numbered pictures can play one after the other as one picture");
   const std::string label = ICON_FA_FILM "  Play " + std::to_string(pictures.size()) + " as one";
   const bool isMade = ImGui::Button(label.c_str(), {-FLT_MIN, 0}) && editor.makeSequence(slot, pictures);
   ui::tooltip(
      (pictures.front() + " to " + pictures.back() + " become one picture that plays them. Keys that switch between them stay.").c_str()
   );
   return isMade;
}

bool PropertiesPanel::sliderOnRelease(const char* id, double& value, float min, float max, const char* format)
{
   const ImGuiID key = ImGui::GetID(id);
   float shown = (_draggedSlider == key) ? _draggedValue : static_cast<float>(value);
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::SliderFloat(id, &shown, min, max, format);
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
   const bool changed = ImGui::IsItemDeactivatedAfterEdit();
   if (changed)
   {
      value = shown;
   }
   return changed;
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
      const int constraint = static_cast<int>(i);
      IkValue value = pose.ik[i];
      ImGui::PushID(constraint);
      ui::property(rig.ikConstraints[i].name.c_str());
      if (rig.ikConstraints[i].hasBend())
      {
         if (ui::iconButton(ICON_FA_RIGHT_LEFT, "Flip the bend: the elbow or knee bends the other way", "Shift+B"))
         {
            value.bendPositive = !value.bendPositive;
            editor.setIkValue(constraint, value);
         }
         ImGui::SameLine();
      }
      if (sliderOnRelease("##mix", value.mix, 0, 1, "mix %.2f"))
      {
         editor.setIkValue(constraint, value);
      }
      ui::tooltip("How strongly the IK pulls the limb to its target (1: fully)");
      ImGui::PopID();
   }
   ui::endProperties();
   const int selected = editor.selectedIkConstraint();
   if (selected < 0)
   {
      ui::hint("Select a hand or foot for its rarer IK options.");
      return;
   }
   ImGui::Spacing();
   ui::heading(rig.ikConstraints[selected].name.c_str());
   if (ui::beginProperties("ikOptions", labelWidth))
   {
      drawIkOptions(editor, selected, pose.ik[selected]);
      ui::endProperties();
   }
}

// Spine's rarer IK options, shown only for the selected limb to keep the panel short.
void PropertiesPanel::drawIkOptions(Editor& editor, int constraint, IkValue value)
{
   const IkConstraintData& ik = editor.rig().ikConstraints[constraint];
   if (ik.hasBend())
   {
      ui::property("softness", "Eases the limb out before it locks straight, so it stops snapping (in pixels)");
      if (sliderOnRelease("##softness", value.softness, 0, maxSoftness, "%.0f px"))
      {
         editor.setIkValue(constraint, value);
      }
   }
   ui::property("stretch", "Grows the limb when the target is out of reach");
   if (ImGui::Checkbox("##stretch", &value.stretch))
   {
      editor.setIkValue(constraint, value);
   }
   if (!ik.hasBend())
   {
      ui::property("compress", "Shrinks the bone when the target is closer than its length");
      if (ImGui::Checkbox("##compress", &value.compress))
      {
         editor.setIkValue(constraint, value);
      }
   }
   ui::property("width", "What stretch and compress do to the width (the same for every frame)");
   if (const auto width = widthCombo("##width", ik.width))
   {
      editor.setIkWidth(constraint, *width);
   }
}
