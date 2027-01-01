#include "editor/theme.h"

#include <cstddef>

#include <IconsFontAwesome6.h>

#include "editor/fallback_letters.h"

extern const unsigned char interRegularFont[];
extern const std::size_t interRegularFont_size;
extern const unsigned char interSemiBoldFont[];
extern const std::size_t interSemiBoldFont_size;
extern const unsigned char iconSolidFont[];
extern const std::size_t iconSolidFont_size;

namespace theme
{
namespace
{
float currentScale = 1.0f;
bool isDarkInUse = true;
AccentColor accentInUse = defaultAccent;
Palette inUse;
ImFont* bold = nullptr;
ImFont* title = nullptr;

// Icons sit a little low in Font Awesome next to Inter's capitals; this lifts them onto the text line.
constexpr float iconBaselineShift = 0.5f;

constexpr float accentHoverShift = 0.15f;
constexpr float accentSoftAlpha = 0.22f;
constexpr float recordSoftAlpha = 0.20f;
// Above this brightness an accent fill gets dark text, below it white.
constexpr float darkTextOnAccentFrom = 0.6f;

// Font Awesome's code points, in the private use area, where Inter has a few glyphs of its own.
const ImWchar iconRanges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};

ImFont* addTextFont(const unsigned char* data, std::size_t size, float pixels)
{
   ImGuiIO& io = ImGui::GetIO();
   ImFontConfig letters;
   letters.GlyphExcludeRanges = iconRanges;
   letters.FontDataOwnedByAtlas = false;
   letters.OversampleH = 2;
   ImFont* font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), pixels, &letters);
   if (font == nullptr)
   {
      return nullptr;
   }

   // Icons merged into every text font, with a fixed advance so icon buttons line up.
   const float iconPixels = pixels * (iconSize / fontSize);
   ImFontConfig icons;
   icons.MergeMode = true;
   icons.FontDataOwnedByAtlas = false;
   icons.PixelSnapH = true;
   icons.GlyphMinAdvanceX = iconPixels * 1.25f;
   icons.GlyphOffset.y = -iconBaselineShift * currentScale;
   io.Fonts->AddFontFromMemoryTTF(
      const_cast<unsigned char*>(iconSolidFont), static_cast<int>(iconSolidFont_size), iconPixels, &icons, iconRanges
   );
   mergeFallbackLetters(pixels);
   return font;
}

void loadFonts()
{
   ImGuiIO& io = ImGui::GetIO();
   io.Fonts->Clear();
   ImFont* regular = addTextFont(interRegularFont, interRegularFont_size, fontSize * currentScale);
   bold = addTextFont(interSemiBoldFont, interSemiBoldFont_size, fontSize * currentScale);
   title = addTextFont(interSemiBoldFont, interSemiBoldFont_size, titleFontSize * currentScale);
   if ((regular == nullptr) || (bold == nullptr) || (title == nullptr))
   {
      // Fall back to ImGui's own font rather than starting without text.
      io.Fonts->Clear();
      ImFontConfig fallback;
      fallback.SizePixels = 13.0f * currentScale;
      regular = io.Fonts->AddFontDefault(&fallback);
      bold = regular;
      title = regular;
   }
   io.FontDefault = regular;
}

ImVec4 withAlpha(const ImVec4& c, float alpha)
{
   return {c.x, c.y, c.z, alpha};
}

ImVec4 mix(const ImVec4& a, const ImVec4& b, float t)
{
   return {a.x + ((b.x - a.x) * t), a.y + ((b.y - a.y) * t), a.z + ((b.z - a.z) * t), a.w + ((b.w - a.w) * t)};
}

// Perceived brightness, 0 to 1 (Rec. 709 weights).
float luminance(const ImVec4& c)
{
   return (0.2126f * c.x) + (0.7152f * c.y) + (0.0722f * c.z);
}

Palette darkColors()
{
   Palette p;
   p.appBackground = {0.086f, 0.090f, 0.102f, 1.0f};
   p.panelBackground = {0.118f, 0.122f, 0.137f, 1.0f};
   p.raisedBackground = {0.141f, 0.145f, 0.165f, 1.0f};
   p.fieldBackground = {0.188f, 0.192f, 0.220f, 1.0f};
   p.fieldHovered = {0.220f, 0.224f, 0.255f, 1.0f};
   p.fieldActive = {0.251f, 0.255f, 0.290f, 1.0f};
   p.border = {0.212f, 0.216f, 0.243f, 1.0f};
   p.text = {0.902f, 0.906f, 0.922f, 1.0f};
   p.textDim = {0.565f, 0.576f, 0.620f, 1.0f};
   p.textFaint = {0.400f, 0.408f, 0.447f, 1.0f};
   p.checkMark = {1, 1, 1, 1};
   p.record = {0.898f, 0.282f, 0.302f, 1.0f};
   p.key = {0.949f, 0.757f, 0.306f, 1.0f};
   p.success = {0.341f, 0.722f, 0.447f, 1.0f};
   p.warning = {0.961f, 0.647f, 0.141f, 1.0f};
   p.danger = {0.937f, 0.396f, 0.396f, 1.0f};
   p.contrast = {1, 1, 1, 1};
   p.shadow = {0, 0, 0, 1};
   p.stageBackground = {0.075f, 0.078f, 0.090f, 1.0f};
   p.canvasBackground = {0.145f, 0.153f, 0.180f, 1.0f};
   p.floatingBackground = withAlpha(p.panelBackground, 0.92f);
   p.sheetBackground = {0.094f, 0.098f, 0.110f, 1.0f};
   p.pixelPreviewBackground = {0.16f, 0.16f, 0.21f, 1.0f};
   p.bone = {0.471f, 0.784f, 1.0f, 0.78f};
   p.selection = {1.0f, 0.863f, 0.314f, 1.0f};
   p.hover = {1, 1, 1, 1};
   p.ikTarget = {1.0f, 0.431f, 0.157f, 0.9f};
   p.handleFill = {0.078f, 0.086f, 0.110f, 0.9f};
   p.pointOutline = {0.078f, 0.086f, 0.110f, 0.9f};
   p.meshWire = {0.471f, 0.784f, 1.0f, 0.59f};
   p.meshPoint = {1, 1, 1, 1};
   p.path = {1.0f, 0.533f, 0.098f, 0.9f};
   p.pathHandle = {1.0f, 0.784f, 0.588f, 0.78f};
   p.hitbox = {0.376f, 0.941f, 0.0f, 0.78f};
   p.hitboxCorner = {0.863f, 1.0f, 0.784f, 1.0f};
   p.mask = {0.949f, 0.392f, 0.706f, 0.95f};
   p.maskCorner = {1.0f, 0.863f, 0.933f, 1.0f};
   p.deformPoint = {1.0f, 0.784f, 0.314f, 0.9f};
   p.deformPushed = {1.0f, 0.471f, 0.157f, 1.0f};
   p.motionEarlier = {1.0f, 0.62f, 0.32f, 1.0f};
   p.motionLater = {0.38f, 0.82f, 1.0f, 1.0f};
   p.motionEvened = {0.667f, 1.0f, 0.549f, 1.0f};
   p.onionBefore = {1.0f, 0.353f, 0.353f, 1.0f};
   p.onionAfter = {0.353f, 1.0f, 0.471f, 1.0f};
   return p;
}

// Light surfaces with dark text; what is drawn on the stage is darker so it stands out on grey.
Palette lightColors()
{
   Palette p;
   p.appBackground = {0.851f, 0.859f, 0.878f, 1.0f};
   p.panelBackground = {0.953f, 0.957f, 0.965f, 1.0f};
   p.raisedBackground = {0.988f, 0.988f, 0.992f, 1.0f};
   p.fieldBackground = {0.878f, 0.886f, 0.906f, 1.0f};
   p.fieldHovered = {0.839f, 0.847f, 0.875f, 1.0f};
   p.fieldActive = {0.800f, 0.812f, 0.843f, 1.0f};
   p.border = {0.776f, 0.784f, 0.812f, 1.0f};
   p.text = {0.098f, 0.106f, 0.125f, 1.0f};
   p.textDim = {0.361f, 0.380f, 0.420f, 1.0f};
   p.textFaint = {0.533f, 0.549f, 0.588f, 1.0f};
   p.checkMark = p.text;
   p.record = {0.839f, 0.192f, 0.220f, 1.0f};
   p.key = {0.820f, 0.553f, 0.0f, 1.0f};
   p.success = {0.169f, 0.565f, 0.290f, 1.0f};
   p.warning = {0.820f, 0.471f, 0.0f, 1.0f};
   p.danger = {0.804f, 0.208f, 0.208f, 1.0f};
   p.contrast = {0, 0, 0, 1};
   p.shadow = {0, 0, 0, 0.6f};
   p.stageBackground = {0.784f, 0.792f, 0.816f, 1.0f};
   p.canvasBackground = {0.906f, 0.910f, 0.925f, 1.0f};
   p.floatingBackground = withAlpha(p.panelBackground, 0.94f);
   p.sheetBackground = {0.976f, 0.976f, 0.984f, 1.0f};
   p.pixelPreviewBackground = {0.851f, 0.855f, 0.882f, 1.0f};
   p.bone = {0.098f, 0.443f, 0.851f, 0.85f};
   p.selection = {0.902f, 0.471f, 0.0f, 1.0f};
   p.hover = {0.098f, 0.106f, 0.125f, 1.0f};
   p.ikTarget = {0.871f, 0.267f, 0.0f, 0.9f};
   p.handleFill = {1, 1, 1, 0.92f};
   p.pointOutline = {0.098f, 0.106f, 0.125f, 0.9f};
   p.meshWire = {0.098f, 0.443f, 0.851f, 0.65f};
   p.meshPoint = {1, 1, 1, 1};
   p.path = {0.902f, 0.412f, 0.0f, 0.95f};
   p.pathHandle = {0.749f, 0.420f, 0.149f, 0.85f};
   p.hitbox = {0.220f, 0.600f, 0.0f, 0.85f};
   p.hitboxCorner = {0.118f, 0.380f, 0.0f, 1.0f};
   p.mask = {0.784f, 0.118f, 0.471f, 0.95f};
   p.maskCorner = {1.0f, 0.863f, 0.933f, 1.0f};
   p.deformPoint = {0.871f, 0.537f, 0.0f, 0.95f};
   p.deformPushed = {0.871f, 0.290f, 0.0f, 1.0f};
   p.motionEarlier = {0.890f, 0.400f, 0.102f, 1.0f};
   p.motionLater = {0.098f, 0.490f, 0.851f, 1.0f};
   p.motionEvened = {0.251f, 0.600f, 0.118f, 1.0f};
   p.onionBefore = {0.941f, 0.235f, 0.235f, 1.0f};
   p.onionAfter = {0.157f, 0.784f, 0.314f, 1.0f};
   return p;
}

// The colours of a theme with an accent colour.
Palette palette(bool isDark, AccentColor accent)
{
   Palette p = isDark ? darkColors() : lightColors();
   p.accent = {accent.r, accent.g, accent.b, 1.0f};
   // Hovering moves the accent away from the surface, pressing towards it.
   const ImVec4 away = isDark ? ImVec4{1, 1, 1, 1} : ImVec4{0, 0, 0, 1};
   p.accentHovered = mix(p.accent, away, accentHoverShift);
   p.accentActive = mix(p.accent, p.panelBackground, accentHoverShift);
   p.accentSoft = withAlpha(p.accent, accentSoftAlpha);
   p.recordSoft = withAlpha(p.record, recordSoftAlpha);
   p.onAccent = (luminance(p.accent) > darkTextOnAccentFrom) ? ImVec4{0.08f, 0.08f, 0.09f, 1.0f} : ImVec4{1, 1, 1, 1};
   return p;
}

void setColors(ImGuiStyle& style, const Palette& p)
{
   ImVec4* c = style.Colors;

   c[ImGuiCol_Text] = p.text;
   c[ImGuiCol_TextDisabled] = p.textDim;
   c[ImGuiCol_WindowBg] = p.panelBackground;
   c[ImGuiCol_ChildBg] = transparent;
   c[ImGuiCol_PopupBg] = p.raisedBackground;
   c[ImGuiCol_Border] = p.border;
   c[ImGuiCol_BorderShadow] = transparent;
   c[ImGuiCol_FrameBg] = p.fieldBackground;
   c[ImGuiCol_FrameBgHovered] = p.fieldHovered;
   c[ImGuiCol_FrameBgActive] = p.fieldActive;
   c[ImGuiCol_TitleBg] = p.appBackground;
   c[ImGuiCol_TitleBgActive] = p.appBackground;
   c[ImGuiCol_TitleBgCollapsed] = p.appBackground;
   c[ImGuiCol_MenuBarBg] = p.appBackground;
   c[ImGuiCol_ScrollbarBg] = transparent;
   c[ImGuiCol_ScrollbarGrab] = withAlpha(p.contrast, 0.12f);
   c[ImGuiCol_ScrollbarGrabHovered] = withAlpha(p.contrast, 0.20f);
   c[ImGuiCol_ScrollbarGrabActive] = withAlpha(p.contrast, 0.28f);
   c[ImGuiCol_CheckMark] = p.checkMark;
   c[ImGuiCol_SliderGrab] = p.accent;
   c[ImGuiCol_SliderGrabActive] = p.accentHovered;
   c[ImGuiCol_Button] = p.fieldBackground;
   c[ImGuiCol_ButtonHovered] = p.fieldHovered;
   c[ImGuiCol_ButtonActive] = p.fieldActive;
   c[ImGuiCol_Header] = p.accentSoft;
   c[ImGuiCol_HeaderHovered] = withAlpha(p.contrast, 0.06f);
   c[ImGuiCol_HeaderActive] = withAlpha(p.contrast, 0.10f);
   c[ImGuiCol_Separator] = p.border;
   c[ImGuiCol_SeparatorHovered] = p.accent;
   c[ImGuiCol_SeparatorActive] = p.accentHovered;
   c[ImGuiCol_ResizeGrip] = transparent;
   c[ImGuiCol_ResizeGripHovered] = p.accentSoft;
   c[ImGuiCol_ResizeGripActive] = p.accent;
   c[ImGuiCol_Tab] = p.appBackground;
   c[ImGuiCol_TabHovered] = p.raisedBackground;
   c[ImGuiCol_TabSelected] = p.panelBackground;
   c[ImGuiCol_TabSelectedOverline] = p.accent;
   c[ImGuiCol_TabDimmed] = p.appBackground;
   c[ImGuiCol_TabDimmedSelected] = p.panelBackground;
   c[ImGuiCol_TabDimmedSelectedOverline] = transparent;
   c[ImGuiCol_DockingPreview] = p.accentSoft;
   c[ImGuiCol_DockingEmptyBg] = p.appBackground;
   c[ImGuiCol_PlotLines] = p.textDim;
   c[ImGuiCol_PlotLinesHovered] = p.accent;
   c[ImGuiCol_PlotHistogram] = p.accent;
   c[ImGuiCol_PlotHistogramHovered] = p.accentHovered;
   c[ImGuiCol_TableHeaderBg] = p.raisedBackground;
   c[ImGuiCol_TableBorderStrong] = p.border;
   c[ImGuiCol_TableBorderLight] = p.border;
   c[ImGuiCol_TableRowBg] = transparent;
   c[ImGuiCol_TableRowBgAlt] = withAlpha(p.contrast, 0.02f);
   c[ImGuiCol_TextLink] = p.accentHovered;
   c[ImGuiCol_TextSelectedBg] = withAlpha(p.accent, 0.35f);
   c[ImGuiCol_DragDropTarget] = p.accent;
   c[ImGuiCol_NavCursor] = p.accent;
   c[ImGuiCol_NavWindowingHighlight] = p.accent;
   c[ImGuiCol_NavWindowingDimBg] = withAlpha(p.shadow, p.shadow.w * 0.5f);
   c[ImGuiCol_ModalWindowDimBg] = withAlpha(p.shadow, p.shadow.w * 0.55f);
}

void setSizes(ImGuiStyle& style)
{
   style = ImGuiStyle();
   style.WindowPadding = {10, 10};
   style.FramePadding = {7, 5};
   style.CellPadding = {6, 4};
   style.ItemSpacing = {8, 6};
   style.ItemInnerSpacing = {6, 4};
   style.IndentSpacing = 16;
   style.ScrollbarSize = 11;
   style.GrabMinSize = 10;
   style.WindowBorderSize = 1;
   style.ChildBorderSize = 1;
   style.PopupBorderSize = 1;
   style.FrameBorderSize = 0;
   style.TabBorderSize = 0;
   style.TabBarBorderSize = 1;
   style.TabBarOverlineSize = 2;
   style.WindowRounding = 6;
   style.ChildRounding = 4;
   style.FrameRounding = 4;
   style.PopupRounding = 6;
   style.ScrollbarRounding = 6;
   style.GrabRounding = 4;
   style.TabRounding = 4;
   style.WindowTitleAlign = {0.0f, 0.5f};
   style.WindowMenuButtonPosition = ImGuiDir_None;
   style.SeparatorTextBorderSize = 1;
   style.SeparatorTextPadding = {0, 4};
   style.DockingSeparatorSize = 3;
   style.SelectableTextAlign = {0, 0.5f};
}
}  // namespace

const Palette& colors()
{
   return inUse;
}

void use(const Appearance& appearance, float displayScale, bool isSystemDark)
{
   const bool dark = (appearance.theme == ThemeChoice::FollowSystem) ? isSystemDark : (appearance.theme == ThemeChoice::Dark);
   const float scale = displayScale * clampTextSize(appearance.textSize);
   const bool hasFonts = bold != nullptr;
   const bool hasNewLetters = takeFallbackFontArrival();
   if (hasFonts && !hasNewLetters && (dark == isDarkInUse) && (scale == currentScale) && (appearance.accent == accentInUse))
   {
      return;
   }
   isDarkInUse = dark;
   accentInUse = appearance.accent;
   inUse = palette(dark, appearance.accent);
   ImGuiStyle& style = ImGui::GetStyle();
   const bool isNewScale = (scale != currentScale) || !hasFonts;
   if (isNewScale)
   {
      currentScale = scale;
      setSizes(style);
      style.ScaleAllSizes(scale);
   }
   if (isNewScale || hasNewLetters)
   {
      loadFonts();
   }
   setColors(style, inUse);
}

float scale()
{
   return currentScale;
}

ImFont* boldFont()
{
   return bold;
}

ImFont* titleFont()
{
   return title;
}

ImVec4 faded(const ImVec4& c, float alpha)
{
   return {c.x, c.y, c.z, c.w * alpha};
}

ImU32 color(const ImVec4& c, float alpha)
{
   return ImGui::ColorConvertFloat4ToU32(faded(c, alpha));
}
}  // namespace theme
