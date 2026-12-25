#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

// How the editor looks, as the artist chose it under View > Appearance or in the preferences.
// Only the editor's interface changes; renders and exports never depend on it.

enum class ThemeChoice
{
   Dark,
   Light,
   FollowSystem,
};

struct AccentColor
{
   float r = 0.0f;
   float g = 0.0f;
   float b = 0.0f;

   bool operator==(const AccentColor&) const = default;
};

constexpr AccentColor defaultAccent{0.302f, 0.553f, 0.965f};

// Interface text size as a factor on top of the display's own scale.
constexpr float smallestTextSize = 0.8f;
constexpr float largestTextSize = 1.6f;

struct Appearance
{
   ThemeChoice theme = ThemeChoice::Dark;
   float textSize = 1.0f;
   AccentColor accent = defaultAccent;

   bool operator==(const Appearance&) const = default;
};

struct NamedAccent
{
   const char* name;
   AccentColor color;
};

struct NamedTextSize
{
   const char* label;
   float factor;
};

// The accent colours (the first is the default) and the text sizes offered in the menus.
std::span<const NamedAccent> accentPresets();
std::span<const NamedTextSize> textSizes();

// "dark", "light" and "system", as saved in the settings and used by the agent tools.
std::string_view themeName(ThemeChoice theme);
std::optional<ThemeChoice> parseThemeName(std::string_view name);

// "#4d8df6"; parsing also takes a preset's name ("blue").
std::string accentHex(AccentColor color);
std::optional<AccentColor> parseAccent(std::string_view text);

float clampTextSize(float factor);
