#include "editor/pixel_panel.h"

#include <array>
#include <cmath>
#include <string>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr int maxZoom = 16;
constexpr float referenceOverlayAlpha = 0.5f;
constexpr float paneGap = 16.0f;
constexpr float labelGap = 6.0f;
constexpr float onionOpacity = 0.35f;
constexpr ImVec2 zoomTextInset{4.0f, 2.0f};  // from the preview's bottom-right corner

}  // namespace

void PixelPanel::setOpen(bool isOpen)
{
   _isFrontRequested = isOpen && !_isOpen;
   _isOpen = isOpen;
}

void PixelPanel::draw(Editor& editor)
{
   if (!_isOpen)
   {
      return;
   }
   if (_isFrontRequested && !ui::isPopupOpen())
   {
      ImGui::SetNextWindowFocus();
   }
   const bool isVisible = ImGui::Begin(windowName, &_isOpen, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
   // A docked tab only comes to the front once its dock is set up, so ask until it shows.
   _isFrontRequested = _isFrontRequested && !(isVisible && !ImGui::IsWindowAppearing());
   editor.beginSettingsWidgets();
   drawHeader(editor);
   editor.endSettingsWidgets("pixel preview settings");
   const CellLayout cell = editor.cell();
   const ImVec2 available = ImGui::GetContentRegionAvail();
   // The real-size sprite only gets its own row when that does not cost the preview a zoom step.
   const float actualHeight = cell.height + ImGui::GetTextLineHeight() + theme::px(labelGap) * 2;
   const int panes = ((_referenceMode == ReferenceMode::SideBySide) && (editor.referenceAnimation() != nullptr)) ? 2 : 1;
   const ImVec2 withStrip{available.x, available.y - actualHeight};
   const bool showStrip = _showActualSize && (fittingZoom(cell, panes, withStrip) == fittingZoom(cell, panes, available));
   drawPreview(editor, {available.x, std::max(1.0f, showStrip ? withStrip.y : available.y)});
   if (showStrip)
   {
      drawActualSize(editor, cell);
   }
   ImGui::End();
}

void PixelPanel::drawHeader(Editor& editor)
{
   static constexpr std::array<ui::Segment, 3> modes{{
      {ICON_FA_TABLE_COLUMNS, "Game frame next to the sprite"},
      {ICON_FA_LAYER_GROUP, "Game frame over the sprite, half transparent"},
      {ICON_FA_EYE_SLASH, "Sprite only"},
   }};
   const ImGuiStyle& style = ImGui::GetStyle();
   const float buttons = ImGui::GetFrameHeight() * 2 + style.ItemSpacing.x;
   const bool hasReference = editor.reference().isLoaded();
   const float modesWidth = hasReference ? ui::segmentedWidth(modes) + style.ItemSpacing.x : 0.0f;
   const float pickerWidth = ImGui::GetContentRegionAvail().x - buttons - modesWidth - style.ItemSpacing.x;
   drawReferencePicker(editor, pickerWidth);
   if (hasReference)
   {
      ImGui::SameLine();
      int mode = static_cast<int>(_referenceMode);
      if (ui::segmented("reference mode", &mode, modes))
      {
         _referenceMode = static_cast<ReferenceMode>(mode);
      }
   }
   ImGui::SameLine(ImGui::GetContentRegionMax().x - buttons);
   if (ui::toggleButton(ICON_FA_IMAGE, _showActualSize, "Show the sprite at real size (when there is room for it)"))
   {
      _showActualSize = !_showActualSize;
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_GEAR, "Preview settings: background, pixel conversion, reference sheet"))
   {
      ImGui::OpenPopup("preview settings");
   }
   drawSettings(editor);
}

void PixelPanel::drawReferencePicker(Editor& editor, float width)
{
   ReferenceSettings& settings = editor.project().settings.reference;
   if (!editor.reference().isLoaded())
   {
      ImGui::AlignTextToFramePadding();
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
      ImGui::TextUnformatted(ICON_FA_IMAGE "  No reference sheet");
      ImGui::PopStyleColor();
      ui::tooltip("Set the game's sprite sheet in the preview settings (gear) to compare with its frames.");
      return;
   }
   ImGui::SetNextItemWidth(std::max(width, theme::px(80)));
   const std::string preview = settings.animation.empty() ? std::string("Pick a game animation") : settings.animation;
   if (ImGui::BeginCombo("##reference", preview.c_str(), ImGuiComboFlags_HeightLarge))
   {
      if (ImGui::IsWindowAppearing())
      {
         ImGui::SetKeyboardFocusHere();
      }
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##filter", ICON_FA_MAGNIFYING_GLASS "  filter, e.g. run_r", _filter, sizeof(_filter));
      for (const std::string& name : editor.reference().names())
      {
         if ((_filter[0] != 0) && (name.find(_filter) == std::string::npos))
         {
            continue;
         }
         if (ImGui::Selectable(name.c_str(), name == settings.animation))
         {
            settings.animation = name;
         }
      }
      ImGui::EndCombo();
   }
   ui::tooltip("A game animation to compare with. Its frames loop on their own length.");
}

ImVec4 PixelPanel::background() const
{
   return _chosenBackground.value_or(theme::colors().pixelPreviewBackground);
}

void PixelPanel::drawSettings(Editor& editor)
{
   ImGui::SetNextWindowSize({theme::px(380), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(12), theme::px(10)});
   const bool open = ImGui::BeginPopup("preview settings");
   ImGui::PopStyleVar();
   if (!open)
   {
      return;
   }
   ProjectSettings& s = editor.project().settings;
   if (ui::section("Preview") && ui::beginProperties("preview", 120))
   {
      ui::property("Background");
      ImVec4 shown = background();
      if (ImGui::ColorEdit3("##background", &shown.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
      {
         _chosenBackground = shown;
      }
      ui::endProperties();
   }

   if (ui::section("Pixel conversion") && ui::beginProperties("conversion", 120))
   {
      ui::property(
         "Inner line share", "How much of a sprite pixel must be covered by the art's black lines to keep a dark line inside the figure."
      );
      float share = static_cast<float>(s.pixel.shrink.innerLineShare);
      if (ImGui::SliderFloat("##share", &share, 0.0f, 1.0f, "%.2f"))
      {
         s.pixel.shrink.innerLineShare = share;
         editor.documentChanged();
      }
      ui::property("Outline");
      if (ImGui::Checkbox("##outline", &s.pixel.shrink.drawOutline))
      {
         editor.documentChanged();
      }
      ui::endProperties();
   }

   if (ui::section("Reference (the game's own frames)"))
   {
      drawReferenceSettings(editor);
   }
   ImGui::EndPopup();
}

void PixelPanel::drawReferenceSettings(Editor& editor)
{
   ProjectSettings& s = editor.project().settings;
   if (ui::beginProperties("reference", 120))
   {
      ui::property("Sheet PNG");
      ui::inputText("##sheet", s.reference.sheet);
      ui::property("Animations JSON");
      ui::inputText("##animations", s.reference.animations);
      ui::endProperties();
   }
   if (ImGui::Button(ICON_FA_ARROWS_ROTATE "  Load reference"))
   {
      editor.reloadReference();
      if (editor.reference().isLoaded())
      {
         editor.showStatus("Reference sheet loaded");
      }
      else
      {
         editor.showError("The reference sheet could not be loaded");
      }
   }
}

int PixelPanel::fittingZoom(const CellLayout& cell, int panes, ImVec2 area) const
{
   const float labelHeight = ImGui::GetTextLineHeight() + theme::px(labelGap);
   const float widthZoom = (area.x - theme::px(paneGap) * (panes + 1)) / static_cast<float>(cell.width * panes);
   const float heightZoom = (area.y - labelHeight - theme::px(paneGap)) / static_cast<float>(cell.height);
   return std::clamp(static_cast<int>(std::floor(std::min(widthZoom, heightZoom))), 1, maxZoom);
}

void PixelPanel::drawPreview(Editor& editor, ImVec2 size)
{
   const CellLayout cell = editor.cell();
   int referenceIndex = 0;
   Texture* reference = (_referenceMode == ReferenceMode::Hidden) ? nullptr : editor.referenceTexture(&referenceIndex);
   const ReferenceAnimation* referenceAnimation = editor.referenceAnimation();
   const bool isSideBySide = (reference != nullptr) && (_referenceMode == ReferenceMode::SideBySide);
   const int panes = isSideBySide ? 2 : 1;

   const ImVec2 origin = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("preview", size);
   const bool hovered = ImGui::IsItemHovered();
   if (hovered)
   {
      handleZoomInput(cell, panes, size);
   }
   const int zoom = (_zoomOverride > 0) ? _zoomOverride : fittingZoom(cell, panes, size);
   const float z = static_cast<float>(zoom);
   const ImVec2 spriteSize{cell.width * z, cell.height * z};
   const float gap = theme::px(paneGap);
   const float labelHeight = ImGui::GetTextLineHeight() + theme::px(labelGap);
   const float totalWidth = spriteSize.x * panes + gap * (panes - 1);
   const ImVec2 spritePane{
      std::floor(origin.x + (size.x - totalWidth) * 0.5f),
      std::floor(origin.y + std::max(0.0f, (size.y - spriteSize.y - labelHeight) * 0.5f))
   };
   const ImVec2 referencePane{spritePane.x + spriteSize.x + gap, spritePane.y};

   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
   const ImU32 backgroundColor = theme::color(background());
   drawSpritePane(editor, draw, spritePane, spriteSize, backgroundColor);
   if ((reference != nullptr) && (referenceAnimation != nullptr))
   {
      // The reference frame with its origin on the sprite's origin: in its own pane, or over the sprite.
      const Vec2 offsetInCell = referenceOffsetInCell(*referenceAnimation, cell.origin);
      const ImVec2 offset{static_cast<float>(offsetInCell.x) * z, static_cast<float>(offsetInCell.y) * z};
      const ImVec2 referenceSize{reference->width() * z, reference->height() * z};
      if (isSideBySide)
      {
         draw->AddRectFilled(referencePane, {referencePane.x + spriteSize.x, referencePane.y + spriteSize.y}, backgroundColor);
         draw->PushClipRect(referencePane, {referencePane.x + spriteSize.x, referencePane.y + spriteSize.y}, true);
         const ImVec2 topLeft{referencePane.x + offset.x, referencePane.y + offset.y};
         draw->AddImage(reference->id(), topLeft, {topLeft.x + referenceSize.x, topLeft.y + referenceSize.y});
         draw->PopClipRect();
      }
      else
      {
         const ImVec2 topLeft{spritePane.x + offset.x, spritePane.y + offset.y};
         draw->AddImage(
            reference->id(),
            topLeft,
            {topLeft.x + referenceSize.x, topLeft.y + referenceSize.y},
            {0, 0},
            {1, 1},
            IM_COL32(255, 255, 255, static_cast<int>(referenceOverlayAlpha * 255))
         );
      }
   }

   // Captions under the panes.
   auto caption = [&](ImVec2 pane, const std::string& text)
   {
      const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
      draw->AddText(
         {pane.x + (spriteSize.x - textSize.x) * 0.5f, pane.y + spriteSize.y + theme::px(labelGap)},
         theme::color(theme::colors().textDim),
         text.c_str()
      );
   };
   const std::string frameText =
      (editor.animation() != nullptr) ? "Sprite  " + std::to_string(editor.frame()) : std::string("Sprite (setup)");
   if (isSideBySide)
   {
      caption(spritePane, frameText);
      caption(referencePane, "Game  " + std::to_string(referenceIndex));
   }
   else
   {
      caption(spritePane, (reference != nullptr) ? frameText + "  +  game " + std::to_string(referenceIndex) : frameText);
   }

   const std::string zoomText = std::to_string(zoom) + "x" + ((_zoomOverride > 0) ? "" : "  fit");
   const ImVec2 zoomSize = ImGui::CalcTextSize(zoomText.c_str());
   draw->AddText(
      {origin.x + size.x - zoomSize.x - theme::px(zoomTextInset.x), origin.y + size.y - zoomSize.y - theme::px(zoomTextInset.y)},
      theme::color(theme::colors().textFaint),
      zoomText.c_str()
   );
   draw->PopClipRect();
   if (hovered)
   {
      ImGui::SetItemTooltip("Mouse wheel: zoom. Double-click: fit.");
   }
}

// Mouse wheel steps the zoom from the current one; a double-click goes back to fitting.
void PixelPanel::handleZoomInput(const CellLayout& cell, int panes, ImVec2 size)
{
   const float wheel = ImGui::GetIO().MouseWheel;
   if (wheel != 0)
   {
      const int current = (_zoomOverride > 0) ? _zoomOverride : fittingZoom(cell, panes, size);
      _zoomOverride = std::clamp(current + ((wheel > 0) ? 1 : -1), 1, maxZoom);
   }
   if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
   {
      _zoomOverride = 0;
   }
}

// The character's sprite, with the neighbouring frames as onion skins.
void PixelPanel::drawSpritePane(Editor& editor, ImDrawList* draw, ImVec2 pane, ImVec2 spriteSize, ImU32 background)
{
   const ImVec2 paneMax{pane.x + spriteSize.x, pane.y + spriteSize.y};
   draw->AddRectFilled(pane, paneMax, background);
   if (editor.view.onion.enabled && (editor.animation() != nullptr))
   {
      const int count = editor.animation()->frameCount;
      if (RenderedFrame* before = editor.cachedFrame(wrapFrame(editor.frame() - 1, count)))
      {
         draw->AddImage(before->spriteTexture.id(), pane, paneMax, {0, 0}, {1, 1}, theme::color(theme::colors().onionBefore, onionOpacity));
      }
      if (RenderedFrame* after = editor.cachedFrame(wrapFrame(editor.frame() + 1, count)))
      {
         draw->AddImage(after->spriteTexture.id(), pane, paneMax, {0, 0}, {1, 1}, theme::color(theme::colors().onionAfter, onionOpacity));
      }
   }
   draw->AddImage(editor.currentFrame().spriteTexture.id(), pane, paneMax);
}

void PixelPanel::drawActualSize(Editor& editor, const CellLayout& cell)
{
   RenderedFrame& frame = editor.currentFrame();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImU32 backgroundColor = theme::color(background());
   const ImVec2 start = ImGui::GetCursorScreenPos();
   const ImVec2 size{static_cast<float>(cell.width), static_cast<float>(cell.height)};
   const ImVec2 q{start.x, start.y + theme::px(labelGap)};
   draw->AddRectFilled(q, {q.x + size.x, q.y + size.y}, backgroundColor);
   draw->AddImage(frame.spriteTexture.id(), q, {q.x + size.x, q.y + size.y});
   draw->AddText(
      {q.x + size.x + theme::px(labelGap), q.y + size.y - ImGui::GetTextLineHeight()}, theme::color(theme::colors().textFaint), "Real size"
   );
   ImGui::Dummy({size.x, size.y + ImGui::GetTextLineHeight() + theme::px(labelGap) * 2});
}
