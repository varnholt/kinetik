#include "editor/event_popup.h"

#include <array>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* popupName = "event popup";
constexpr float popupWidth = 300.0f;
constexpr float labelWidth = 64.0f;
constexpr float buttonWidth = 80.0f;
// Offered while the rig has no events yet: the ones most games start with.
constexpr std::array<const char*, 4> suggestedNames{"footstep", "hit", "spawn", "sound"};
}  // namespace

void EventPopup::open(Editor& editor, int frame, int event)
{
   _frame = frame;
   _event = event;
   _name.clear();
   _value = {};
   if (event >= 0)
   {
      const Rig& rig = editor.rig();
      _name = rig.events[event].name;
      const Key<EventValue>* key = findKey(editor.animation()->events[event], frame);
      _value = (key != nullptr) ? key->value : rig.events[event].defaults;
   }
   _openRequested = true;
}

void EventPopup::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(popupName);
      _openRequested = false;
   }
   ImGui::SetNextWindowSize({theme::px(popupWidth), 0});
   if (!ImGui::BeginPopup(popupName))
   {
      return;
   }
   if (editor.animation() == nullptr)
   {
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
      return;
   }
   const std::string title =
      std::string(ICON_FA_FLAG "  ") + ((_event < 0) ? "New event" : "Event") + " on frame " + std::to_string(_frame);
   ui::heading(title.c_str());
   ImGui::Spacing();
   if (ui::beginProperties("event", labelWidth))
   {
      ui::property("Name", "What the game listens for, e.g. footstep or hit");
      if (ImGui::IsWindowAppearing())
      {
         ImGui::SetKeyboardFocusHere();
      }
      ui::inputText("##name", _name);
      ui::endProperties();
   }
   drawNameChoices(editor);
   drawValues();
   drawButtons(editor);
   ImGui::EndPopup();
}

// One click picks a name the rig already uses, so the same event is never spelled two ways.
void EventPopup::drawNameChoices(Editor& editor)
{
   std::vector<std::string> names;
   for (const EventData& event : editor.rig().events)
   {
      names.push_back(event.name);
   }
   if (names.empty())
   {
      names.assign(suggestedNames.begin(), suggestedNames.end());
   }
   const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
   for (size_t i = 0; i < names.size(); ++i)
   {
      const float width = ImGui::CalcTextSize(names[i].c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
      if ((i > 0) && (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width < right))
      {
         ImGui::SameLine();
      }
      const bool isChosen = names[i] == _name;
      ImGui::PushStyleColor(ImGuiCol_Button, isChosen ? theme::accentSoft : theme::fieldBackground);
      if (ImGui::SmallButton(names[i].c_str()))
      {
         _name = names[i];
      }
      ImGui::PopStyleColor();
   }
   ImGui::Spacing();
}

void EventPopup::drawValues()
{
   if (!ImGui::CollapsingHeader("Values for the game (optional)"))
   {
      return;
   }
   if (ui::beginProperties("values", labelWidth))
   {
      ui::property("Number", "A whole number, e.g. how much damage a hit does");
      ImGui::InputInt("##int", &_value.intValue);
      ui::property("Decimal", "A decimal number, e.g. a strength");
      ImGui::InputDouble("##float", &_value.floatValue, 0, 0, "%.3f");
      ui::property("Text", "Any text, e.g. the ground a footstep is on");
      ui::inputText("##string", _value.stringValue);
      ui::endProperties();
   }
}

void EventPopup::drawButtons(Editor& editor)
{
   ImGui::Separator();
   ImGui::Spacing();
   const float width = theme::px(buttonWidth);
   if (_event >= 0)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::danger);
      if (ImGui::Button(ICON_FA_TRASH_CAN "  Delete", {width, 0}))
      {
         editor.removeEvent(_event, _frame);
         ImGui::CloseCurrentPopup();
      }
      ImGui::PopStyleColor();
      ImGui::SameLine();
   }
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
   ImGui::BeginDisabled(_name.empty());
   if (ui::primaryButton((_event < 0) ? "Add" : "Save", {width, 0}) || (!_name.empty() && ImGui::IsKeyPressed(ImGuiKey_Enter)))
   {
      apply(editor);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndDisabled();
}

void EventPopup::apply(Editor& editor)
{
   const bool isRenamed = (_event >= 0) && (editor.rig().events[_event].name != _name);
   if (isRenamed)
   {
      editor.removeEvent(_event, _frame);
   }
   editor.setEvent(_frame, _name, _value);
}
