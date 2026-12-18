#include <algorithm>

#include "core/hitboxes.h"
#include "core/slot_edits.h"
#include "editor/editor.h"
#include "editor/event_popup.h"

// Colour, draw order, event and hitbox edits, and their commands. Like pose changes they are
// keyed on the current frame (auto key), kept unkeyed until K is pressed, or change the setup
// pose when no animation is open.

void Editor::setSlotColor(int slot, const Color& color)
{
   beginEdit("change colour");
   applySlotColor(slot, color);
}

void Editor::applySlotColor(int slot, const Color& color)
{
   Animation* a = animation();
   if ((a != nullptr) && !isAutoKeyOn)
   {
      Pose changed = pose();
      changed.colors[slot] = color;
      _pendingPose = std::move(changed);
      _isCurrentFrameValid = false;
      return;
   }
   if (a == nullptr)
   {
      _project->spine.rig.slots[slot].color = color;
   }
   else
   {
      setKeyHoldingBefore(a->colors[slot], _frame, color, rig().slots[slot].color);
   }
   documentChanged();
}

void Editor::setSlotBlend(int slot, BlendMode blend)
{
   editRig("change blend mode", [this, slot, blend] { _project->spine.rig.slots[slot].blend = blend; });
}

void Editor::setDrawOrder(const DrawOrder& order)
{
   Animation* a = animation();
   if (a == nullptr)
   {
      edit("change draw order", [&] { reorderSlots(*_project, order); });
      _pendingPose.reset();
      return;
   }
   if (!isAutoKeyOn)
   {
      Pose changed = pose();
      changed.drawOrder = order;
      _pendingPose = std::move(changed);
      _isCurrentFrameValid = false;
      return;
   }
   edit(
      "change draw order",
      [&]
      {
         setKeyHoldingBefore(a->drawOrder, _frame, order, setupDrawOrder(static_cast<int>(rig().slots.size())));
         for (auto& key : a->drawOrder)
         {
            key.curve.type = CurveType::Stepped;
         }
      }
   );
}

bool Editor::hasSelectedSlots() const
{
   return hasProject() && !slotsOfBone(_project->spine.rig, _selectedBone).empty();
}

void Editor::moveSelectedInDrawOrder(DrawStep step)
{
   const std::vector<int> slots = slotsOfBone(rig(), _selectedBone);
   if (slots.empty())
   {
      return;
   }
   const DrawOrder& current = pose().drawOrder;
   const DrawOrder moved = movedInDrawOrder(current, slots, step);
   if (moved == current)
   {
      showStatus("Already there");
      return;
   }
   setDrawOrder(moved);
}

void Editor::setEvent(int frame, const std::string& name, const EventValue& value)
{
   Animation* a = animation();
   if ((a == nullptr) || name.empty())
   {
      return;
   }
   edit(
      "set event " + name,
      [&]
      {
         Rig& rig = _project->spine.rig;
         if (rig.findEvent(name) < 0)
         {
            rig.events.push_back({name, {}, {}});
         }
         setKey(a->events[rig.findEvent(name)], frame, value);
      }
   );
}

void Editor::removeEvent(int event, int frame)
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   edit(
      "delete event",
      [&]
      {
         removeKey(a->events[event], frame);
         std::erase_if(a->events, [](const auto& entry) { return entry.second.empty(); });
      }
   );
}

void Editor::openEventPopup(int frame, int event)
{
   if (animation() != nullptr)
   {
      _eventPopup->open(*this, frame, event);
   }
}

void Editor::addHitboxToSelectedBone()
{
   if (!hasProject() || (_selectedBone < 0))
   {
      return;
   }
   edit("add hitbox", [this] { addHitbox(*_project, _selectedBone); });
   _pendingPose.reset();
   view.showHitboxes = true;
   showStatus("Hitbox added: drag its corners on the stage, double-click an edge for one more corner");
}

void Editor::removeHitbox(int slot, const std::string& name)
{
   edit("delete hitbox", [&] { ::removeHitbox(*_project, slot, name); });
   _pendingPose.reset();
}

void Editor::setHitboxCorners(int slot, const std::string& name, const std::vector<Vec2>& corners)
{
   auto& boxes = _project->spine.rig.slots[slot].boundingBoxes;
   const auto box = std::ranges::find(boxes, name, &BoundingBoxAttachment::name);
   if (box == boxes.end())
   {
      return;
   }
   box->vertices = corners;
   documentChanged();
}

void Editor::registerSlotCommands()
{
   auto hasSlots = [this] { return hasSelectedSlots(); };
   auto hasAnimation = [this] { return animation() != nullptr; };

   addCommand(
      "Bring to front",
      "Ctrl+Shift+]",
      ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_RightBracket,
      [this] { moveSelectedInDrawOrder(DrawStep::ToFront); },
      hasSlots
   );
   addCommand(
      "Bring forward", "Ctrl+]", ImGuiMod_Ctrl | ImGuiKey_RightBracket, [this] { moveSelectedInDrawOrder(DrawStep::Forward); }, hasSlots
   );
   addCommand(
      "Send backward", "Ctrl+[", ImGuiMod_Ctrl | ImGuiKey_LeftBracket, [this] { moveSelectedInDrawOrder(DrawStep::Backward); }, hasSlots
   );
   addCommand(
      "Send to back",
      "Ctrl+Shift+[",
      ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_LeftBracket,
      [this] { moveSelectedInDrawOrder(DrawStep::ToBack); },
      hasSlots
   );
   addCommand(
      "Add event on this frame...",
      "Shift+E",
      ImGuiMod_Shift | ImGuiKey_E,
      [this] { openEventPopup(_frame); },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Add a hitbox to the selected bone",
      "",
      0,
      [this] { addHitboxToSelectedBone(); },
      [this] { return hasProject() && (_selectedBone >= 0); }
   );
   addCommand(
      "Toggle hitboxes", "Shift+H", ImGuiMod_Shift | ImGuiKey_H, [this] { view.showHitboxes = !view.showHitboxes; }, [] { return true; }
   );
}
