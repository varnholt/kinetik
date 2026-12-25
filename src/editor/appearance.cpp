#include "editor/appearance.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace
{
constexpr std::array<NamedAccent, 6> accents{{
   {"Blue", defaultAccent},
   {"Violet", {0.596f, 0.416f, 0.945f}},
   {"Teal", {0.110f, 0.667f, 0.631f}},
   {"Green", {0.298f, 0.686f, 0.314f}},
   {"Orange", {0.949f, 0.522f, 0.169f}},
   {"Pink", {0.906f, 0.329f, 0.584f}},
}};

constexpr std::array<NamedTextSize, 5> sizes{{
   {"90 %", 0.9f},
   {"100 %", 1.0f},
   {"115 %", 1.15f},
   {"130 %", 1.3f},
   {"150 %", 1.5f},
}};

constexpr float channelMaximum = 255.0f;
constexpr size_t hexDigits = 6;

bool equalsIgnoringCase(std::string_view a, std::string_view b)
{
   return std::ranges::equal(
      a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); }
   );
}

int channelByte(float value)
{
   return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * channelMaximum));
}
}  // namespace

std::span<const NamedAccent> accentPresets()
{
   return accents;
}

std::span<const NamedTextSize> textSizes()
{
   return sizes;
}

std::string_view themeName(ThemeChoice theme)
{
   switch (theme)
   {
      case ThemeChoice::Light:
         return "light";
      case ThemeChoice::FollowSystem:
         return "system";
      case ThemeChoice::Dark:
         break;
   }
   return "dark";
}

std::optional<ThemeChoice> parseThemeName(std::string_view name)
{
   for (const ThemeChoice theme : {ThemeChoice::Dark, ThemeChoice::Light, ThemeChoice::FollowSystem})
   {
      if (equalsIgnoringCase(name, themeName(theme)))
      {
         return theme;
      }
   }
   return std::nullopt;
}

std::string accentHex(AccentColor color)
{
   char text[8];
   std::snprintf(text, sizeof(text), "#%02x%02x%02x", channelByte(color.r), channelByte(color.g), channelByte(color.b));
   return text;
}

std::optional<AccentColor> parseAccent(std::string_view text)
{
   for (const NamedAccent& preset : accents)
   {
      if (equalsIgnoringCase(text, preset.name))
      {
         return preset.color;
      }
   }
   if (text.starts_with('#'))
   {
      text.remove_prefix(1);
   }
   if ((text.size() != hexDigits) || !std::ranges::all_of(text, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
   {
      return std::nullopt;
   }
   const auto channel = [&](size_t index)
   { return static_cast<float>(std::stoi(std::string(text.substr(index * 2, 2)), nullptr, 16)) / channelMaximum; };
   return AccentColor{channel(0), channel(1), channel(2)};
}

float clampTextSize(float factor)
{
   if (!std::isfinite(factor))
   {
      return 1.0f;
   }
   return std::clamp(factor, smallestTextSize, largestTextSize);
}
