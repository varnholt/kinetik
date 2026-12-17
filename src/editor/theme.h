#pragma once

#include <imgui.h>

// The editor's look: one dark palette, spacing, rounding and fonts, used by every panel.
namespace theme
{
// Surfaces, darkest to lightest.
constexpr ImVec4 appBackground{0.086f, 0.090f, 0.102f, 1.0f};
constexpr ImVec4 panelBackground{0.118f, 0.122f, 0.137f, 1.0f};
constexpr ImVec4 raisedBackground{0.141f, 0.145f, 0.165f, 1.0f};
constexpr ImVec4 fieldBackground{0.188f, 0.192f, 0.220f, 1.0f};
constexpr ImVec4 fieldHovered{0.220f, 0.224f, 0.255f, 1.0f};
constexpr ImVec4 fieldActive{0.251f, 0.255f, 0.290f, 1.0f};
constexpr ImVec4 border{0.212f, 0.216f, 0.243f, 1.0f};

constexpr ImVec4 text{0.902f, 0.906f, 0.922f, 1.0f};
constexpr ImVec4 textDim{0.565f, 0.576f, 0.620f, 1.0f};
constexpr ImVec4 textFaint{0.400f, 0.408f, 0.447f, 1.0f};

// The one accent colour, and the colours that carry a meaning.
constexpr ImVec4 accent{0.302f, 0.553f, 0.965f, 1.0f};
constexpr ImVec4 accentHovered{0.388f, 0.620f, 1.0f, 1.0f};
constexpr ImVec4 accentActive{0.239f, 0.475f, 0.878f, 1.0f};
constexpr ImVec4 accentSoft{0.302f, 0.553f, 0.965f, 0.22f};
constexpr ImVec4 record{0.898f, 0.282f, 0.302f, 1.0f};
constexpr ImVec4 recordSoft{0.898f, 0.282f, 0.302f, 0.20f};
constexpr ImVec4 key{0.949f, 0.757f, 0.306f, 1.0f};
constexpr ImVec4 success{0.341f, 0.722f, 0.447f, 1.0f};
constexpr ImVec4 warning{0.961f, 0.647f, 0.141f, 1.0f};
constexpr ImVec4 danger{0.937f, 0.396f, 0.396f, 1.0f};

// Onion skin tints: earlier frames red, later frames green.
inline ImU32 onionBeforeTint(int alpha)
{
   return IM_COL32(255, 90, 90, alpha);
}

inline ImU32 onionAfterTint(int alpha)
{
   return IM_COL32(90, 255, 120, alpha);
}

// Base sizes in pixels at 100 % display scale.
constexpr float fontSize = 15.0f;
constexpr float iconSize = 13.5f;
constexpr float titleFontSize = 22.0f;

// Sets the style for the given display scale (1.0 = 96 dpi) and loads the fonts.
void apply(float scale);

// The display scale `apply` was called with; panels multiply their fixed sizes with it.
float scale();
inline float px(float size)
{
   return size * scale();
}

ImFont* boldFont();
ImFont* titleFont();

ImU32 color(const ImVec4& c, float alpha = 1.0f);
}  // namespace theme
