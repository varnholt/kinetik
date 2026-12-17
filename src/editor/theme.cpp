#include "editor/theme.h"

#include <cstddef>

#include <IconsFontAwesome6.h>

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
float displayScale = 1.0f;
ImFont* bold = nullptr;
ImFont* title = nullptr;

// Icons sit a little low in Font Awesome next to Inter's capitals; this lifts them onto the text line.
constexpr float iconBaselineShift = 0.5f;

ImFont* addTextFont(const unsigned char* data, std::size_t size, float pixels)
{
   ImGuiIO& io = ImGui::GetIO();
   ImFontConfig letters;
   letters.FontDataOwnedByAtlas = false;
   letters.OversampleH = 2;
   ImFont* font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), pixels, &letters);
   if (font == nullptr)
   {
      return nullptr;
   }

   // Icons merged into every text font, with a fixed advance so icon buttons line up.
   static const ImWchar iconRanges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};
   const float iconPixels = pixels * (iconSize / fontSize);
   ImFontConfig icons;
   icons.MergeMode = true;
   icons.FontDataOwnedByAtlas = false;
   icons.PixelSnapH = true;
   icons.GlyphMinAdvanceX = iconPixels * 1.25f;
   icons.GlyphOffset.y = -iconBaselineShift * displayScale;
   io.Fonts->AddFontFromMemoryTTF(
      const_cast<unsigned char*>(iconSolidFont), static_cast<int>(iconSolidFont_size), iconPixels, &icons, iconRanges
   );
   return font;
}

void loadFonts()
{
   ImGuiIO& io = ImGui::GetIO();
   io.Fonts->Clear();
   ImFont* regular = addTextFont(interRegularFont, interRegularFont_size, fontSize * displayScale);
   bold = addTextFont(interSemiBoldFont, interSemiBoldFont_size, fontSize * displayScale);
   title = addTextFont(interSemiBoldFont, interSemiBoldFont_size, titleFontSize * displayScale);
   if ((regular == nullptr) || (bold == nullptr) || (title == nullptr))
   {
      // Fall back to ImGui's own font rather than starting without text.
      io.Fonts->Clear();
      ImFontConfig fallback;
      fallback.SizePixels = 13.0f * displayScale;
      regular = io.Fonts->AddFontDefault(&fallback);
      bold = regular;
      title = regular;
   }
   io.FontDefault = regular;
}

void setColors(ImGuiStyle& style)
{
   ImVec4* c = style.Colors;
   const ImVec4 transparent{0, 0, 0, 0};

   c[ImGuiCol_Text] = text;
   c[ImGuiCol_TextDisabled] = textDim;
   c[ImGuiCol_WindowBg] = panelBackground;
   c[ImGuiCol_ChildBg] = transparent;
   c[ImGuiCol_PopupBg] = raisedBackground;
   c[ImGuiCol_Border] = border;
   c[ImGuiCol_BorderShadow] = transparent;
   c[ImGuiCol_FrameBg] = fieldBackground;
   c[ImGuiCol_FrameBgHovered] = fieldHovered;
   c[ImGuiCol_FrameBgActive] = fieldActive;
   c[ImGuiCol_TitleBg] = appBackground;
   c[ImGuiCol_TitleBgActive] = appBackground;
   c[ImGuiCol_TitleBgCollapsed] = appBackground;
   c[ImGuiCol_MenuBarBg] = appBackground;
   c[ImGuiCol_ScrollbarBg] = transparent;
   c[ImGuiCol_ScrollbarGrab] = {1, 1, 1, 0.12f};
   c[ImGuiCol_ScrollbarGrabHovered] = {1, 1, 1, 0.20f};
   c[ImGuiCol_ScrollbarGrabActive] = {1, 1, 1, 0.28f};
   c[ImGuiCol_CheckMark] = {1, 1, 1, 1};
   c[ImGuiCol_SliderGrab] = accent;
   c[ImGuiCol_SliderGrabActive] = accentHovered;
   c[ImGuiCol_Button] = fieldBackground;
   c[ImGuiCol_ButtonHovered] = fieldHovered;
   c[ImGuiCol_ButtonActive] = fieldActive;
   c[ImGuiCol_Header] = accentSoft;
   c[ImGuiCol_HeaderHovered] = {1, 1, 1, 0.06f};
   c[ImGuiCol_HeaderActive] = {1, 1, 1, 0.10f};
   c[ImGuiCol_Separator] = border;
   c[ImGuiCol_SeparatorHovered] = accent;
   c[ImGuiCol_SeparatorActive] = accentHovered;
   c[ImGuiCol_ResizeGrip] = transparent;
   c[ImGuiCol_ResizeGripHovered] = accentSoft;
   c[ImGuiCol_ResizeGripActive] = accent;
   c[ImGuiCol_Tab] = appBackground;
   c[ImGuiCol_TabHovered] = raisedBackground;
   c[ImGuiCol_TabSelected] = panelBackground;
   c[ImGuiCol_TabSelectedOverline] = accent;
   c[ImGuiCol_TabDimmed] = appBackground;
   c[ImGuiCol_TabDimmedSelected] = panelBackground;
   c[ImGuiCol_TabDimmedSelectedOverline] = transparent;
   c[ImGuiCol_DockingPreview] = accentSoft;
   c[ImGuiCol_DockingEmptyBg] = appBackground;
   c[ImGuiCol_PlotLines] = textDim;
   c[ImGuiCol_PlotLinesHovered] = accent;
   c[ImGuiCol_PlotHistogram] = accent;
   c[ImGuiCol_PlotHistogramHovered] = accentHovered;
   c[ImGuiCol_TableHeaderBg] = raisedBackground;
   c[ImGuiCol_TableBorderStrong] = border;
   c[ImGuiCol_TableBorderLight] = border;
   c[ImGuiCol_TableRowBg] = transparent;
   c[ImGuiCol_TableRowBgAlt] = {1, 1, 1, 0.02f};
   c[ImGuiCol_TextLink] = accentHovered;
   c[ImGuiCol_TextSelectedBg] = {accent.x, accent.y, accent.z, 0.35f};
   c[ImGuiCol_DragDropTarget] = accent;
   c[ImGuiCol_NavCursor] = accent;
   c[ImGuiCol_NavWindowingHighlight] = accent;
   c[ImGuiCol_NavWindowingDimBg] = {0, 0, 0, 0.5f};
   c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.55f};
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

void apply(float scale)
{
   displayScale = scale;
   ImGuiStyle& style = ImGui::GetStyle();
   setSizes(style);
   setColors(style);
   style.ScaleAllSizes(scale);
   loadFonts();
}

float scale()
{
   return displayScale;
}

ImFont* boldFont()
{
   return bold;
}

ImFont* titleFont()
{
   return title;
}

ImU32 color(const ImVec4& c, float alpha)
{
   return ImGui::ColorConvertFloat4ToU32({c.x, c.y, c.z, c.w * alpha});
}
}  // namespace theme
