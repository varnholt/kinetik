#include "editor/appearance_controls.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float swatchSize = 22.0f;
constexpr float swatchGap = 6.0f;
constexpr float labelWidth = 110.0f;
constexpr float sameSizeTolerance = 0.001f;

struct ThemeOption
{
   ThemeChoice theme;
   const char* label;
   const char* tip;
};

constexpr std::array<ThemeOption, 3> themeOptions{{
   {ThemeChoice::Dark, "Dark", "Light text on dark panels"},
   {ThemeChoice::Light, "Light", "Dark text on light panels, for bright rooms"},
   {ThemeChoice::FollowSystem, "Follow system", "Dark or light, as the system (or the browser) is set"},
}};

void setTheme(Editor& editor, ThemeChoice theme)
{
   Appearance appearance = editor.appearance();
   appearance.theme = theme;
   editor.setAppearance(appearance);
}

void setTextSize(Editor& editor, float factor)
{
   Appearance appearance = editor.appearance();
   appearance.textSize = factor;
   editor.setAppearance(appearance);
}

void setAccent(Editor& editor, AccentColor accent)
{
   Appearance appearance = editor.appearance();
   appearance.accent = accent;
   editor.setAppearance(appearance);
}

bool isSameSize(float a, float b)
{
   return std::abs(a - b) < sameSizeTolerance;
}

// The offered size next to the current one; `step` +1 is larger, -1 smaller. The same at the ends.
float neighbourTextSize(float current, int step)
{
   const auto sizes = textSizes();
   if (step > 0)
   {
      const auto larger = std::ranges::find_if(sizes, [&](const NamedTextSize& s) { return s.factor > current + sameSizeTolerance; });
      return (larger != sizes.end()) ? larger->factor : current;
   }
   const auto smaller =
      std::ranges::find_if(sizes.rbegin(), sizes.rend(), [&](const NamedTextSize& s) { return s.factor < current - sameSizeTolerance; });
   return (smaller != sizes.rend()) ? smaller->factor : current;
}

ImVec4 swatchColor(AccentColor accent)
{
   return {accent.r, accent.g, accent.b, 1.0f};
}

// A row of round colour buttons, the chosen one ringed, and a picker for any other colour.
void drawAccentSwatches(Editor& editor)
{
   const AccentColor current = editor.appearance().accent;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float size = theme::px(swatchSize);
   for (const NamedAccent& preset : accentPresets())
   {
      ImGui::PushID(preset.name);
      const ImVec2 at = ImGui::GetCursorScreenPos();
      if (ImGui::InvisibleButton("##swatch", {size, size}))
      {
         setAccent(editor, preset.color);
      }
      ui::tooltip(preset.name);
      const ImVec2 centre{at.x + (size * 0.5f), at.y + (size * 0.5f)};
      draw->AddCircleFilled(centre, size * 0.38f, theme::color(swatchColor(preset.color)));
      if ((preset.color == current) || ImGui::IsItemHovered())
      {
         draw->AddCircle(
            centre, size * 0.48f, theme::color(theme::colors().text, (preset.color == current) ? 1.0f : 0.4f), 0, theme::px(1.5f)
         );
      }
      ImGui::SameLine(0, theme::px(swatchGap));
      ImGui::PopID();
   }
   ImVec4 picked = swatchColor(current);
   if (ImGui::ColorEdit3("##accent", &picked.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
   {
      setAccent(editor, {picked.x, picked.y, picked.z});
   }
   ui::tooltip("Any other accent colour");
}
}  // namespace

namespace appearance_controls
{
void drawMenu(Editor& editor)
{
   const Appearance& appearance = editor.appearance();
   ImGui::SeparatorText("Theme");
   for (const ThemeOption& option : themeOptions)
   {
      if (ImGui::MenuItem(option.label, nullptr, appearance.theme == option.theme))
      {
         setTheme(editor, option.theme);
      }
   }
   ImGui::SeparatorText("Text size");
   for (const NamedTextSize& size : textSizes())
   {
      if (ImGui::MenuItem(size.label, nullptr, isSameSize(appearance.textSize, size.factor)))
      {
         setTextSize(editor, size.factor);
      }
   }
   ImGui::SeparatorText("Accent colour");
   drawAccentSwatches(editor);
   ImGui::Separator();
   if (ImGui::MenuItem("More in Preferences..."))
   {
      editor.openPreferences();
   }
}

void drawSettings(Editor& editor)
{
   if (!ui::beginProperties("appearance", labelWidth))
   {
      return;
   }
   const Appearance& appearance = editor.appearance();

   ui::property("Theme", "Follow system switches with the system's dark or light setting (in the browser: the browser's).");
   std::array<ui::Segment, themeOptions.size()> segments{};
   int selected = 0;
   for (size_t i = 0; i < themeOptions.size(); ++i)
   {
      segments[i] = {themeOptions[i].label, themeOptions[i].tip};
      if (themeOptions[i].theme == appearance.theme)
      {
         selected = static_cast<int>(i);
      }
   }
   if (ui::segmented("theme", &selected, segments))
   {
      setTheme(editor, themeOptions[static_cast<size_t>(selected)].theme);
   }

   ui::property("Text size", "Scales the whole interface: text, buttons and panels.");
   const auto sizes = textSizes();
   const auto current = std::ranges::find_if(sizes, [&](const NamedTextSize& s) { return isSameSize(s.factor, appearance.textSize); });
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##text size", (current != sizes.end()) ? current->label : "Custom"))
   {
      for (const NamedTextSize& size : sizes)
      {
         if (ImGui::Selectable(size.label, isSameSize(size.factor, appearance.textSize)))
         {
            setTextSize(editor, size.factor);
         }
      }
      ImGui::EndCombo();
   }

   ui::property("Accent colour", "The colour of selections, the main buttons and the current frame.");
   drawAccentSwatches(editor);
   ui::endProperties();
   ui::hint("The look of the editor only: renders and exports stay the same.");
}

void addCommands(Editor& editor)
{
   const auto always = [] { return true; };
   for (const ThemeOption& option : themeOptions)
   {
      const ThemeChoice theme = option.theme;
      editor.addCommand(std::string("Theme: ") + option.label, "", 0, [&editor, theme] { setTheme(editor, theme); }, always);
   }
   editor.addCommand(
      "Larger interface text", "", 0, [&editor] { setTextSize(editor, neighbourTextSize(editor.appearance().textSize, 1)); }, always
   );
   editor.addCommand(
      "Smaller interface text", "", 0, [&editor] { setTextSize(editor, neighbourTextSize(editor.appearance().textSize, -1)); }, always
   );
}
}  // namespace appearance_controls
