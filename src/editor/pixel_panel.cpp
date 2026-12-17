#include "editor/pixel_panel.h"

#include <cmath>

#include "editor/editor.h"

namespace
{
constexpr int maxZoom = 16;
constexpr float referenceOverlayAlpha = 0.5f;
}  // namespace

void PixelPanel::draw(Editor& editor)
{
   ImGui::Begin("Sprite");
   RenderedFrame& frame = editor.current();
   const CellLayout cell = editor.cell();

   ImGui::SetNextItemWidth(120);
   ImGui::SliderInt("Zoom", &_zoom, 1, maxZoom, "%dx");
   ImGui::SameLine();
   ImGui::ColorEdit3("Background", &_background.x, ImGuiColorEditFlags_NoInputs);
   ImGui::SameLine();
   ImGui::Checkbox("Overlay reference", &_overlay);
   ImGui::SetItemTooltip("Draws the game's frame half transparent over the sprite instead of next to it.");
   drawReferencePicker(editor);

   const float z = static_cast<float>(_zoom);
   const ImVec2 spriteSize{cell.width * z, cell.height * z};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImU32 background = ImGui::ColorConvertFloat4ToU32(_background);

   // The puppet's sprite, with onion skins.
   ImVec2 p = ImGui::GetCursorScreenPos();
   draw->AddRectFilled(p, {p.x + spriteSize.x, p.y + spriteSize.y}, background);
   if (editor.view.onion.enabled && (editor.animation() != nullptr))
   {
      const int count = editor.animation()->frameCount;
      if (RenderedFrame* before = editor.cachedFrame(((editor.frame() - 1) % count + count) % count))
      {
         draw->AddImage(before->spriteTexture.id(), p, {p.x + spriteSize.x, p.y + spriteSize.y}, {0, 0}, {1, 1}, IM_COL32(255, 90, 90, 90));
      }
      if (RenderedFrame* after = editor.cachedFrame((editor.frame() + 1) % count))
      {
         draw->AddImage(after->spriteTexture.id(), p, {p.x + spriteSize.x, p.y + spriteSize.y}, {0, 0}, {1, 1}, IM_COL32(90, 255, 120, 90));
      }
   }
   draw->AddImage(frame.spriteTexture.id(), p, {p.x + spriteSize.x, p.y + spriteSize.y});

   // The game's frame, origin on origin.
   int referenceIndex = 0;
   Texture* reference = editor.referenceTexture(&referenceIndex);
   const ReferenceAnimation* r = editor.referenceAnimation();
   if ((reference != nullptr) && (r != nullptr))
   {
      const float dx = (std::floor(static_cast<float>(cell.origin.x)) - static_cast<float>(r->origin.x)) * z;
      const float dy = (std::floor(static_cast<float>(cell.origin.y)) - static_cast<float>(r->origin.y)) * z;
      const ImVec2 refSize{reference->width() * z, reference->height() * z};
      if (_overlay)
      {
         const ImVec2 q{p.x + dx, p.y + dy};
         draw->AddImage(reference->id(), q, {q.x + refSize.x, q.y + refSize.y}, {0, 0}, {1, 1},
                        IM_COL32(255, 255, 255, static_cast<int>(referenceOverlayAlpha * 255)));
      }
      else
      {
         const ImVec2 q{p.x + spriteSize.x + 8 + dx, p.y + dy};
         draw->AddRectFilled({p.x + spriteSize.x + 8, p.y}, {p.x + spriteSize.x * 2 + 8, p.y + spriteSize.y}, background);
         draw->AddImage(reference->id(), q, {q.x + refSize.x, q.y + refSize.y});
      }
   }
   ImGui::Dummy({spriteSize.x * ((reference != nullptr) && !_overlay ? 2.0f : 1.0f) + 8, spriteSize.y});
   if (reference != nullptr)
   {
      ImGui::TextDisabled("left: puppet frame %d   right: %s frame %d", editor.frame(), r->name.c_str(), referenceIndex);
   }

   // Real size and double size, as in the game.
   ImGui::SeparatorText("Actual size");
   for (int s : {1, 2, 3})
   {
      const ImVec2 q = ImGui::GetCursorScreenPos();
      const ImVec2 sz{static_cast<float>(cell.width * s), static_cast<float>(cell.height * s)};
      draw->AddRectFilled(q, {q.x + sz.x, q.y + sz.y}, background);
      draw->AddImage(frame.spriteTexture.id(), q, {q.x + sz.x, q.y + sz.y});
      ImGui::Dummy(sz);
      ImGui::SameLine();
   }
   ImGui::NewLine();
   ImGui::End();
}

void PixelPanel::drawReferencePicker(Editor& editor)
{
   ReferenceSettings& settings = editor.project().settings.reference;
   if (!editor.reference().isLoaded())
   {
      ImGui::TextDisabled("No reference sheet (set one in Export > Reference)");
      return;
   }
   ImGui::SetNextItemWidth(220);
   if (ImGui::BeginCombo("Reference", settings.animation.c_str()))
   {
      ImGui::SetNextItemWidth(-1);
      ImGui::InputTextWithHint("##filter", "filter, e.g. run_r", _filter, sizeof(_filter));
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
   ImGui::SetItemTooltip("A game animation to compare with. Its frames loop on their own length.");
}
