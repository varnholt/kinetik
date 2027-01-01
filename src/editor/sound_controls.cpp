#include "editor/sound_controls.h"

#include <algorithm>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float volumeWidth = 52.0f;
constexpr float gap = 4.0f;
constexpr float percent = 100.0f;
}  // namespace

void sound_controls::draw(Editor& editor)
{
   SoundSettings settings = editor.userSettings().sound;
   const char* tip = settings.isMuted ? "Sounds of events: off (click to hear them)" : "Sounds of events: on (click to mute)";
   if (ui::toggleButton(settings.isMuted ? ICON_FA_VOLUME_XMARK : ICON_FA_VOLUME_HIGH, !settings.isMuted, tip))
   {
      settings.isMuted = !settings.isMuted;
   }
   ImGui::SameLine(0, theme::px(gap));
   ImGui::SetNextItemWidth(theme::px(volumeWidth));
   float volume = settings.volume * percent;
   if (ImGui::SliderFloat("##volume", &volume, 0.0f, percent, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
   {
      settings.volume = volume / percent;
      settings.isMuted = false;
   }
   ui::tooltip("How loud the editor plays sounds; exported videos keep each event's own volume");
   editor.setSoundSettings(settings);
}

float sound_controls::width()
{
   return ImGui::GetFrameHeight() + theme::px(gap) + theme::px(volumeWidth);
}

bool sound_controls::isNeeded(Editor& editor)
{
   return editor.canPlaySounds() && editor.hasProject() &&
          std::ranges::any_of(editor.rig().events, [](const EventData& event) { return !event.audio.empty(); });
}
