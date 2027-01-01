#include "editor/slot_properties.h"

#include <array>
#include <string>

#include <IconsFontAwesome6.h>

#include "core/masks.h"
#include "core/slot_edits.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
constexpr float orderListRows = 8.0f;  // the draw order list scrolls beyond this many parts
constexpr const char* orderPayload = "draw order slot";

struct ColorPreset
{
   const char* icon;
   const char* tip;
   Color color;
};

// One click for the colours animations use most.
constexpr std::array<ColorPreset, 3> colorPresets{{
   {ICON_FA_ROTATE_LEFT, "Normal: as drawn", {1, 1, 1, 1}},
   {ICON_FA_BURST, "Hit: tinted red", {1, 0.35, 0.35, 1}},
   {ICON_FA_EYE_SLASH, "Invisible: faded out", {1, 1, 1, 0}},
}};

const char* slotIcon(const SlotData& slot)
{
   if (!slot.boundingBoxes.empty())
   {
      return ICON_FA_VECTOR_SQUARE;
   }
   return slot.clippings.empty() ? ICON_FA_IMAGE : ICON_FA_CROP_SIMPLE;
}

std::string orderHint(Editor& editor)
{
   if (editor.animation() == nullptr)
   {
      return "Setup order: every animation starts from it.";
   }
   return "Changes are keyed on frame " + std::to_string(editor.frame()) + ". Front at the top.";
}
}  // namespace

void SlotProperties::drawColors(Editor& editor)
{
   std::vector<int> slots = slotsOfBone(editor.rig(), editor.selectedBone());
   std::erase_if(slots, [&editor](int slot) { return editor.rig().slots[slot].attachments.empty(); });  // hitboxes only
   if (slots.empty() || !ui::section("Colour"))
   {
      return;
   }
   const Pose& pose = editor.pose();
   if (ui::beginProperties("colors", labelWidth))
   {
      for (int slot : slots)
      {
         drawColorRow(editor, slot, pose.colors[slot]);
         drawTintBlackRow(editor, slot, pose.darkColors[slot]);
      }
      ui::endProperties();
   }
   ui::hint("Tint, transparency and tint black are keyed on this frame while animating.");
   ImGui::Spacing();
   ui::heading("Blend mode");
   if (ui::beginProperties("blends", labelWidth))
   {
      for (int slot : slots)
      {
         drawBlendRow(editor, slot);
      }
      ui::endProperties();
   }
   ui::hint("Add and Screen brighten what is behind (fire, glow), Multiply darkens it (shadow).");
   ImGui::Spacing();
}

void SlotProperties::drawBlendRow(Editor& editor, int slot)
{
   ImGui::PushID(slot);
   ui::property(editor.rig().slots[slot].name.c_str(), "How this part is laid over the parts behind it");
   int blend = static_cast<int>(editor.rig().slots[slot].blend);
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
   if (ImGui::Combo("##blend", &blend, "Normal\0Add\0Multiply\0Screen\0"))
   {
      editor.setSlotBlend(slot, static_cast<BlendMode>(blend));
   }
   ImGui::PopID();
}

void SlotProperties::drawColorRow(Editor& editor, int slot, const Color& color)
{
   ImGui::PushID(slot);
   ui::property(editor.rig().slots[slot].name.c_str(), "Tint (white: as drawn) and transparency of this part");
   if (const Animation* a = editor.animation())
   {
      ui::keyMarker(hasKeyOn(a->colors, slot, editor.frame()));
   }
   for (const ColorPreset& preset : colorPresets)
   {
      if (ui::iconButton(preset.icon, preset.tip, nullptr, !(color == preset.color)))
      {
         editor.setSlotColor(slot, preset.color);
      }
      ImGui::SameLine(0, theme::px(2));
   }
   const ImVec4 swatch{static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b), static_cast<float>(color.a)};
   if (ImGui::ColorButton(
          "##swatch", swatch, ImGuiColorEditFlags_AlphaPreviewHalf, {ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()}
       ))
   {
      ImGui::OpenPopup("picker");
      _hasPickerChange = false;
   }
   ui::tooltip("Pick any colour and transparency");
   if (ImGui::BeginPopup("picker"))
   {
      float picked[4] = {swatch.x, swatch.y, swatch.z, swatch.w};
      if (ImGui::ColorPicker4("##picker", picked, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
      {
         // One undo step for everything picked while the popup is open; the stage follows live.
         if (!_hasPickerChange)
         {
            editor.beginEdit("change colour");
            _hasPickerChange = true;
         }
         editor.applySlotColor(slot, {picked[0], picked[1], picked[2], picked[3]});
      }
      ImGui::EndPopup();
   }
   ImGui::PopID();
}

void SlotProperties::drawTintBlackRow(Editor& editor, int slot, const std::optional<Color>& dark)
{
   ImGui::PushID(slot);
   ui::property("  tint black", "The colour the part's black pixels take (Spine's tint black). Off: shadows as drawn.");
   if (const Animation* a = editor.animation(); (a != nullptr) && dark)
   {
      ui::keyMarker(hasKeyOn(a->darkColors, slot, editor.frame()));
   }
   bool isOn = editor.rig().slots[slot].dark.has_value();
   if (ImGui::Checkbox("##dark", &isOn))
   {
      editor.setSlotTintBlack(slot, isOn);
   }
   ui::tooltip(isOn ? "Turn tint black off (drops its keys)" : "Turn tint black on");
   if (dark && editor.rig().slots[slot].dark)
   {
      ImGui::SameLine();
      const ImVec4 shadow{static_cast<float>(dark->r), static_cast<float>(dark->g), static_cast<float>(dark->b), 1};
      if (ImGui::ColorButton("##shadow", shadow, ImGuiColorEditFlags_NoAlpha, {ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()}))
      {
         ImGui::OpenPopup("dark picker");
         _hasPickerChange = false;
      }
      ui::tooltip("Pick the colour of the shadows");
      if (ImGui::BeginPopup("dark picker"))
      {
         float rgb[] = {shadow.x, shadow.y, shadow.z};
         if (ImGui::ColorPicker3("##rgb", rgb))
         {
            // One undo step for everything picked while the popup is open; the stage follows live.
            if (!_hasPickerChange)
            {
               editor.beginEdit("change tint black");
               _hasPickerChange = true;
            }
            editor.applySlotDarkColor(slot, {rgb[0], rgb[1], rgb[2], 1});
         }
         ImGui::EndPopup();
      }
   }
   ImGui::PopID();
}

void SlotProperties::drawDrawOrder(Editor& editor)
{
   if (editor.rig().slots.size() < 2 || !ui::section("Draw order"))
   {
      return;
   }
   drawOrderButtons(editor);
   drawOrderList(editor, editor.pose().drawOrder);
   ui::hint(orderHint(editor).c_str());
   ImGui::Spacing();
}

void SlotProperties::drawOrderButtons(Editor& editor)
{
   struct OrderButton
   {
      const char* icon;
      const char* command;
   };
   static constexpr std::array<OrderButton, 4> buttons{{
      {ICON_FA_ANGLES_UP, "Bring to front"},
      {ICON_FA_ANGLE_UP, "Bring forward"},
      {ICON_FA_ANGLE_DOWN, "Send backward"},
      {ICON_FA_ANGLES_DOWN, "Send to back"},
   }};
   for (const OrderButton& button : buttons)
   {
      const Command* c = editor.findCommand(button.command);
      const std::string tip = std::string(button.command) + ": the selected bone's parts";
      if (ui::iconButton(button.icon, tip.c_str(), c->shortcutLabel.c_str(), c->isEnabled()))
      {
         c->run();
      }
      ImGui::SameLine(0, theme::px(2));
   }
   ImGui::NewLine();
}

// The parts front to back; drag one to a new place, click one to select its bone.
void SlotProperties::drawOrderList(Editor& editor, const DrawOrder& order)
{
   const Rig& rig = editor.rig();
   const float height =
      ImGui::GetTextLineHeightWithSpacing() * std::min(orderListRows, static_cast<float>(order.size())) + ImGui::GetStyle().WindowPadding.y;
   ImGui::BeginChild("draw order", {0, height}, ImGuiChildFlags_Borders);
   // A newly selected bone's frontmost part scrolls into view once.
   bool isScrollWanted = editor.selectedBone() != _orderScrolledTo;
   _orderScrolledTo = editor.selectedBone();
   for (int position = static_cast<int>(order.size()) - 1; position >= 0; --position)
   {
      const int slot = order[position];
      const SlotData& data = rig.slots[slot];
      ImGui::PushID(slot);
      const bool isSelected = data.bone == editor.selectedBone();
      const std::string label = std::string(slotIcon(data)) + "  " + data.name;
      if (ImGui::Selectable(label.c_str(), isSelected))
      {
         editor.selectBone(data.bone);
      }
      if (isSelected && isScrollWanted)
      {
         ui::scrollIntoView();
         isScrollWanted = false;
      }
      if (ImGui::BeginDragDropSource())
      {
         ImGui::SetDragDropPayload(orderPayload, &slot, sizeof(slot));
         ImGui::TextUnformatted(data.name.c_str());
         ImGui::EndDragDropSource();
      }
      if (ImGui::BeginDragDropTarget())
      {
         if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(orderPayload))
         {
            const int dragged = *static_cast<const int*>(payload->Data);
            editor.setDrawOrder(movedToPosition(order, dragged, position));
         }
         ImGui::EndDragDropTarget();
      }
      ImGui::PopID();
   }
   ImGui::EndChild();
}

// The eye that shows or hides a hitbox or mask on this frame.
void SlotProperties::drawShownToggle(Editor& editor, int slot, const std::string& name)
{
   const bool isShown = editor.pose().attachments[slot] == name;
   const char* showTip =
      (editor.animation() != nullptr) ? "Active on this frame: click to switch (keyed)" : "Active in the setup pose: click to switch";
   if (ui::toggleButton(isShown ? ICON_FA_EYE : ICON_FA_EYE_SLASH, isShown, showTip))
   {
      editor.setAttachment(slot, isShown ? AttachmentName() : AttachmentName(name));
   }
}

void SlotProperties::drawHitboxes(Editor& editor)
{
   const int bone = editor.selectedBone();
   if ((bone < 0) || !ui::section("Hitboxes"))
   {
      return;
   }
   const Rig& rig = editor.rig();
   for (int slot : slotsOfBone(rig, bone))
   {
      for (const BoundingBoxAttachment& box : rig.slots[slot].boundingBoxes)
      {
         ImGui::PushID(slot);
         ImGui::PushID(box.name.c_str());
         drawShownToggle(editor, slot, box.name);
         ImGui::SameLine();
         ImGui::AlignTextToFramePadding();
         ImGui::TextUnformatted(box.name.c_str());
         ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
         if (ui::iconButton(ICON_FA_TRASH_CAN, "Delete this hitbox"))
         {
            editor.removeHitbox(slot, box.name);
            ImGui::PopID();
            ImGui::PopID();
            return;
         }
         ImGui::PopID();
         ImGui::PopID();
      }
   }
   if (ImGui::Button(ICON_FA_PLUS "  Add hitbox"))
   {
      editor.addHitboxToSelectedBone();
   }
   ui::tooltip("A polygon on this bone that the game can test for hits; it is exported with every frame");
   ui::hint("Drag the corners on the stage. Double-click an edge for a new corner, right-click a corner to remove it.");
   ImGui::Spacing();
}

void SlotProperties::drawMasks(Editor& editor)
{
   const int bone = editor.selectedBone();
   if ((bone < 0) || !ui::section("Masks"))
   {
      return;
   }
   const Rig& rig = editor.rig();
   for (int slot : slotsOfBone(rig, bone))
   {
      for (const ClippingAttachment& mask : rig.slots[slot].clippings)
      {
         ImGui::PushID(slot);
         ImGui::PushID(mask.name.c_str());
         const bool isUnchanged = drawMask(editor, slot, mask);
         ImGui::PopID();
         ImGui::PopID();
         if (!isUnchanged)
         {
            return;  // the slots may be in another order now
         }
      }
   }
   if (ImGui::Button(ICON_FA_PLUS "  Add mask"))
   {
      editor.addMaskToBone(bone);
   }
   ui::tooltip("An outline on this bone: of the parts it cuts, only what is inside shows");
   ui::hint("Drag the corners on the stage. Double-click an edge for a new corner, right-click a corner to remove it.");
   ImGui::Spacing();
}

// One mask's rows: shown or hidden, name, delete, and the parts it cuts. False when the rig changed.
bool SlotProperties::drawMask(Editor& editor, int slot, const ClippingAttachment& mask)
{
   drawShownToggle(editor, slot, mask.name);
   ImGui::SameLine();
   const std::string id = std::to_string(slot) + "/" + mask.name;
   if (_namedMask != id)
   {
      _maskName = mask.name;
   }
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
   ui::inputText("##name", _maskName);
   if (ImGui::IsItemActive())
   {
      _namedMask = id;
   }
   else if (_namedMask == id)
   {
      _namedMask.clear();
      if (ImGui::IsItemDeactivatedAfterEdit() && (_maskName != mask.name))
      {
         return !editor.renameMask(slot, mask.name, _maskName);
      }
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_TRASH_CAN, "Delete this mask"))
   {
      editor.removeMask(slot, mask.name);
      return false;
   }
   const MaskedParts parts = partsCutBy(editor.rig(), slot, mask);
   MaskedParts chosen = parts;
   if (ui::beginProperties("masked parts", labelWidth))
   {
      drawMaskedPart(editor, "cuts from", "The first part this mask cuts, in the draw order from back to front", chosen.first);
      drawMaskedPart(editor, "up to", "The last part this mask cuts; parts in front of it show whole", chosen.last);
      ui::endProperties();
   }
   if ((chosen.first == parts.first) && (chosen.last == parts.last))
   {
      return true;
   }
   // A choice past the other end takes the other end along: one part is cut then.
   if (chosen.first > chosen.last)
   {
      (chosen.first != parts.first) ? (chosen.last = chosen.first) : (chosen.first = chosen.last);
   }
   editor.setMaskedParts(slot, mask.name, chosen.first, chosen.last);
   return false;
}

void SlotProperties::drawMaskedPart(Editor& editor, const char* label, const char* help, int& part)
{
   const Rig& rig = editor.rig();
   ui::property(label, help);
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo((std::string("##") + label).c_str(), (part >= 0) ? rig.slots[part].name.c_str() : "(no part)"))
   {
      for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
      {
         if (isPictureSlot(rig, slot) && ImGui::Selectable(rig.slots[slot].name.c_str(), slot == part))
         {
            part = slot;
         }
      }
      ImGui::EndCombo();
   }
}
