#include "editor/event_popup.h"

#include <array>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float popupWidth = 300.0f;
constexpr float labelWidth = 64.0f;
constexpr float buttonWidth = 80.0f;
constexpr double percent = 100.0;
// Offered while the rig has no events yet: the ones most games start with.
constexpr std::array<const char*, 4> suggestedNames{"footstep", "hit", "spawn", "sound"};
}  // namespace

void EventPopup::open(Editor& editor, int frame, int event)
{
   _frame = frame;
   _event = event;
   _name.clear();
   _value = {};
   _sound.clear();
   _soundError.clear();
   if (event >= 0)
   {
      const Rig& rig = editor.rig();
      _name = rig.events[event].name;
      _sound = rig.events[event].audio;
      const Key<EventValue>* key = findKey(editor.animation()->events[event], frame);
      _value = (key != nullptr) ? key->value : rig.events[event].defaults;
   }
   _openRequested = true;
}

void EventPopup::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
   }
   ImGui::SetNextWindowSize({theme::px(popupWidth), 0});
   if (!ImGui::BeginPopup(windowName))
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
   drawSound(editor);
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
      ImGui::PushStyleColor(ImGuiCol_Button, isChosen ? theme::colors().accentSoft : theme::colors().fieldBackground);
      if (ImGui::SmallButton(names[i].c_str()))
      {
         _name = names[i];
         const int known = editor.rig().findEvent(_name);
         if (known >= 0)
         {
            _sound = editor.rig().events[known].audio;
            _value = editor.rig().events[known].defaults;
         }
      }
      ImGui::PopStyleColor();
   }
   ImGui::Spacing();
}

// The sound belongs to the event, so every footstep sounds alike; how loud it is and from which
// side belongs to this frame.
void EventPopup::drawSound(Editor& editor)
{
   if (!ui::beginProperties("sound", labelWidth))
   {
      return;
   }
   ui::property("Sound", "Plays with this event, on every frame that has it. It is copied into the character's sounds folder on save");
   const float iconsWidth = _sound.empty() ? 0.0f : (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x) * 2;
   const std::string label = std::string(ICON_FA_MUSIC "  ") + (_sound.empty() ? "Choose a sound..." : _sound) + "###choosesound";
   if (ImGui::Button(label.c_str(), {ImGui::GetContentRegionAvail().x - iconsWidth, 0}))
   {
      askForFileToOpen(
         FileChoice::Sound,
         [this, &editor](const std::filesystem::path& file)
         {
            const auto name = editor.takeInSound(file);
            _sound = name.value_or(_sound);
            _soundError = name ? std::string() : name.error();
         }
      );
   }
   ui::tooltip("Pick a WAV, OGG or MP3 file");
   if (!_sound.empty())
   {
      ImGui::SameLine();
      const bool isPlayable = editor.canPlaySounds() && (editor.project().soundClip(_sound) != nullptr);
      if (ui::iconButton(ICON_FA_PLAY, isPlayable ? "Hear it" : "This sound cannot be played here", nullptr, isPlayable))
      {
         editor.playSound(_sound, _value);
      }
      ImGui::SameLine();
      if (ui::iconButton(ICON_FA_XMARK, "No sound for this event"))
      {
         _sound.clear();
      }
      ui::property("Volume", "How loud it is on this frame");
      float volume = static_cast<float>(_value.volume * percent);
      if (ImGui::SliderFloat("##volume", &volume, 0.0f, percent, "%.0f%%"))
      {
         _value.volume = volume / percent;
      }
      ui::property("Balance", "From which side it comes on this frame: -100 left, 0 both, 100 right");
      float balance = static_cast<float>(_value.balance * percent);
      if (ImGui::SliderFloat("##balance", &balance, -percent, percent, "%.0f"))
      {
         _value.balance = balance / percent;
      }
   }
   ui::endProperties();
   if (!_sound.empty() && (editor.project().soundClip(_sound) == nullptr))
   {
      ui::hint(("The file " + _sound + " is missing or not a sound").c_str());
   }
   if (!_soundError.empty())
   {
      ui::hint(_soundError.c_str());
   }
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
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().danger);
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
   editor.editAsOne("set event " + _name, [&] { applyChanges(editor); });
}

void EventPopup::applyChanges(Editor& editor)
{
   const bool isRenamed = (_event >= 0) && (editor.rig().events[_event].name != _name);
   if (isRenamed)
   {
      editor.removeEvent(_event, _frame);
   }
   editor.setEvent(_frame, _name, _value);
   editor.setEventSound(_name, _sound);
}
