#include "editor/skins_panel.h"

#include <algorithm>
#include <cstdio>

#include <IconsFontAwesome6.h>

#include "core/mesh_edits.h"
#include "core/skins.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float rowThumbnailSize = 32.0f;
constexpr float pickerThumbnailSize = 40.0f;
constexpr float pickerWidth = 300.0f;
constexpr float pickerMaxHeight = 420.0f;
constexpr const char* newSkinBaseName = "skin";

// The label of a part: its slot, and the attachment name when the slot swaps between several.
std::string partLabel(const Rig& rig, int slot, const std::string& name)
{
   const std::string& slotName = rig.slots[slot].name;
   return (rig.attachmentNames(slot).size() > 1) ? slotName + " \xc2\xb7 " + name : slotName;
}
}  // namespace

void SkinsPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   drawSkinList(editor);
   ImGui::Spacing();
   drawParts(editor, editor.shownSkin());
   ImGui::End();
}

// --- the list of skins -----------------------------------------------------------------------

void SkinsPanel::drawSkinList(Editor& editor)
{
   const float buttonWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
   if (ImGui::Button(ICON_FA_PLUS "  New skin", {buttonWidth, 0}))
   {
      addSkin(editor, false);
   }
   ui::tooltip("A new skin: it shows the default parts until you give it its own");
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_CLONE "  Duplicate", {buttonWidth, 0}))
   {
      addSkin(editor, true);
   }
   ui::tooltip("A new skin with the same parts as the one shown, to make a variant of it");
   ImGui::Spacing();

   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(4), theme::px(1)});
   for (int skin = defaultSkin; skin < static_cast<int>(editor.rig().skins.size()); ++skin)
   {
      ImGui::PushID(skin);
      drawSkinRow(editor, skin);
      ImGui::PopID();
   }
   ImGui::PopStyleVar();
}

void SkinsPanel::drawSkinRow(Editor& editor, int skin)
{
   if (skin == _renamedSkin)
   {
      drawRenameField(editor, skin);
      return;
   }
   const bool isShown = skin == editor.shownSkin();
   const bool isDefault = skin == defaultSkin;
   const std::string label = std::string(isDefault ? ICON_FA_USER "   " : ICON_FA_SHIRT "   ") + editor.rig().skinName(skin);
   const float buttonsWidth = isDefault ? 0.0f : (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x) * 2;
   ImGui::PushStyleColor(ImGuiCol_Header, theme::colors().accentSoft);
   if (ImGui::Selectable(
          label.c_str(),
          isShown,
          ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick,
          {ImGui::GetContentRegionAvail().x - buttonsWidth, ImGui::GetFrameHeight()}
       ))
   {
      editor.showSkin(skin);
      if (!isDefault && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
      {
         _renamedSkin = skin;
         std::snprintf(_renameBuffer, sizeof(_renameBuffer), "%s", editor.rig().skinName(skin).c_str());
      }
   }
   ImGui::PopStyleColor();
   ui::tooltip(
      isDefault ? "The rig's own parts. Other skins show them wherever they have no part of their own."
                : "Click: show this skin. Double-click: rename it."
   );
   if (isDefault)
   {
      return;
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_PEN, "Rename this skin"))
   {
      _renamedSkin = skin;
      std::snprintf(_renameBuffer, sizeof(_renameBuffer), "%s", editor.rig().skinName(skin).c_str());
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_TRASH, "Delete this skin (Undo brings it back)"))
   {
      deleteSkin(editor, skin);
   }
}

void SkinsPanel::drawRenameField(Editor& editor, int skin)
{
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::IsWindowAppearing() || !ImGui::IsAnyItemActive())
   {
      ImGui::SetKeyboardFocusHere();
   }
   const bool entered = ImGui::InputText("##rename", _renameBuffer, sizeof(_renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
   if (ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      _renamedSkin = notRenaming;
      return;
   }
   if (!entered && !ImGui::IsItemDeactivated())
   {
      return;
   }
   _renamedSkin = notRenaming;
   const std::string name = _renameBuffer;
   if (name.empty() || (name == editor.rig().skinName(skin)))
   {
      return;
   }
   if (editor.rig().findSkin(name).has_value())
   {
      editor.showStatus("There is already a skin called " + name);
      return;
   }
   editor.edit(
      "rename skin",
      [&]
      {
         Project& project = editor.project();
         renameSkinOfMeshes(project, project.spine.rig.skins[skin].name, name);
         project.spine.rig.skins[skin].name = name;
      }
   );
   editor.showSkin(skin);
}

void SkinsPanel::addSkin(Editor& editor, bool copyShown)
{
   const Rig& rig = editor.rig();
   const int shown = editor.shownSkin();
   Skin skin;
   skin.name = uniqueSkinName(rig, (copyShown && (shown != defaultSkin)) ? rig.skinName(shown) : std::string(newSkinBaseName));
   if (copyShown && (shown != defaultSkin))
   {
      skin.attachments = rig.skins[shown].attachments;
      skin.paths = rig.skins[shown].paths;
   }
   editor.edit(copyShown ? "duplicate skin" : "new skin", [&] { editor.project().spine.rig.skins.push_back(skin); });
   const int added = static_cast<int>(editor.rig().skins.size()) - 1;
   editor.showSkin(added);
   editor.bringToFront(windowName);
   // The new skin's name is ready to type over, so it gets a real name right away.
   _renamedSkin = added;
   std::snprintf(_renameBuffer, sizeof(_renameBuffer), "%s", skin.name.c_str());
   editor.showStatus("Added the skin " + skin.name + ": type its name, then pick images for its parts below");
}

void SkinsPanel::deleteSkin(Editor& editor, int skin)
{
   const std::string name = editor.rig().skinName(skin);
   editor.edit("delete skin", [&] { editor.project().spine.rig.skins.erase(editor.project().spine.rig.skins.begin() + skin); });
   editor.showSkin(defaultSkin);
   editor.showStatus("Deleted the skin " + name);
}

// --- the parts of the shown skin -------------------------------------------------------------

void SkinsPanel::drawParts(Editor& editor, int skin)
{
   const std::string title = "Parts of " + editor.rig().skinName(skin) + "###parts";
   if (!ui::section(title.c_str()))
   {
      return;
   }
   if (skin == defaultSkin)
   {
      ui::hint(
         editor.rig().skins.empty() ? "Make a skin to swap a whole set of parts at once: an outfit, a team colour, a variant."
                                    : "These are the rig's own parts. Pick another skin to give it its own images."
      );
      return;
   }
   ui::hint("Pick an image for any part. Parts left on \"default\" show the default skin's image.");
   ImGui::Spacing();
   const Rig& rig = editor.rig();
   const int marker = editor.project().markerSlot();
   // Front to back, as the parts lie on top of each other.
   for (int slot = static_cast<int>(rig.slots.size()) - 1; slot >= 0; --slot)
   {
      if (slot == marker)
      {
         continue;
      }
      for (const std::string& name : rig.attachmentNames(slot))
      {
         ImGui::PushID(slot);
         ImGui::PushID(name.c_str());
         drawPartRow(editor, skin, slot, name);
         ImGui::PopID();
         ImGui::PopID();
      }
   }
}

// One row per part: its picture, its name and the image the skin gives it. A click selects the
// part's bone, so it is easy to find on the stage, and opens the images to pick from.
void SkinsPanel::drawPartRow(Editor& editor, int skin, int slot, const std::string& name)
{
   const Rig& rig = editor.rig();
   const RegionAttachment* own = rig.skins[skin].find(slot, name);
   const RegionAttachment* shown = rig.resolveAttachment(slot, name, skin);
   const bool isSelected = rig.slots[slot].bone == editor.selectedBone();
   const float size = theme::px(rowThumbnailSize);
   const float lineHeight = ImGui::GetTextLineHeight();
   const float rowHeight = std::max(size, lineHeight * 2) + theme::px(4);
   const float resetWidth = (own != nullptr) ? ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x : 0.0f;

   const ImVec2 rowStart = ImGui::GetCursorScreenPos();
   const float rowWidth = ImGui::GetContentRegionAvail().x - resetWidth;
   ImGui::PushStyleColor(ImGuiCol_Header, theme::colors().accentSoft);
   if (ImGui::Selectable("##part", isSelected, ImGuiSelectableFlags_AllowOverlap, {rowWidth, rowHeight}))
   {
      editor.selectBone(rig.slots[slot].bone);
      ImGui::OpenPopup("##images");
   }
   ImGui::PopStyleColor();
   ui::tooltip(
      own != nullptr ? "Click to pick another image for this part" : "Shows the default skin's image. Click to give it one of this skin."
   );

   ImDrawList* draw = ImGui::GetWindowDrawList();
   if (shown != nullptr)
   {
      drawThumbnail(editor, shown->imageName(), {rowStart.x + theme::px(2), rowStart.y + (rowHeight - size) * 0.5f}, size);
   }
   const float textX = rowStart.x + size + theme::px(10);
   const float textY = rowStart.y + (rowHeight - lineHeight * 2) * 0.5f;
   draw->PushClipRect(rowStart, {rowStart.x + rowWidth, rowStart.y + rowHeight}, true);
   draw->AddText({textX, textY}, theme::color(theme::colors().text), partLabel(rig, slot, name).c_str());
   draw->AddText(
      {textX, textY + lineHeight},
      theme::color((own != nullptr) ? theme::colors().accentHovered : theme::colors().textFaint),
      (own != nullptr) ? own->imageName().c_str() : "default"
   );
   draw->PopClipRect();

   if (own != nullptr)
   {
      ImGui::SameLine();
      ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, rowStart.y + (rowHeight - ImGui::GetFrameHeight()) * 0.5f});
      if (ui::iconButton(ICON_FA_XMARK, "Use the default skin's image again"))
      {
         editor.edit("use default part", [&] { editor.project().spine.rig.skins[skin].remove(slot, name); });
      }
      // Below the whole row, not below the smaller button.
      ImGui::SetCursorScreenPos({rowStart.x, rowStart.y + rowHeight});
      ImGui::Dummy({0, 0});
   }
   drawImagePicker(editor, skin, slot, name);
}

void SkinsPanel::drawImagePicker(Editor& editor, int skin, int slot, const std::string& name)
{
   ImGui::SetNextWindowSizeConstraints({theme::px(pickerWidth), 0}, {FLT_MAX, theme::px(pickerMaxHeight)});
   if (!ImGui::BeginPopup("##images"))
   {
      return;
   }
   if (ImGui::IsWindowAppearing())
   {
      _folderImages = editor.project().imagesInFolder();
      _thumbnails.clear();  // picks up images changed on disk since
      _filter[0] = 0;
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::InputTextWithHint("##filter", ICON_FA_MAGNIFYING_GLASS "  Find an image", _filter, sizeof(_filter));
   const RegionAttachment* own = editor.rig().skins[skin].find(slot, name);
   if (ImGui::Selectable("default (the default skin's image)", own == nullptr))
   {
      editor.edit("use default part", [&] { editor.project().spine.rig.skins[skin].remove(slot, name); });
   }
   const float size = theme::px(pickerThumbnailSize);
   for (const std::string& image : _folderImages)
   {
      if (image.find(_filter) == std::string::npos)
      {
         continue;
      }
      const bool isCurrent = (own != nullptr) && (own->imageName() == image);
      const ImVec2 topLeft = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable(("##" + image).c_str(), isCurrent, ImGuiSelectableFlags_None, {0, size}))
      {
         swapImage(editor, skin, slot, name, image);
      }
      drawThumbnail(editor, image, topLeft, size);
      ImGui::GetWindowDrawList()->AddText(
         {topLeft.x + size + theme::px(8), topLeft.y + (size - ImGui::GetFontSize()) * 0.5f},
         theme::color(theme::colors().text),
         image.c_str()
      );
   }
   ImGui::EndPopup();
}

void SkinsPanel::swapImage(Editor& editor, int skin, int slot, const std::string& name, const std::string& image)
{
   const RegionAttachment* base = findAttachmentInAnySkin(editor.rig(), slot, name);
   if (base == nullptr)
   {
      return;
   }
   const Project& project = editor.project();
   const auto loaded = loadPng(project.spine.imagesFolder / (image + ".png"));
   const RegionAttachment part = swappedPart(*base, project.image(base->imageName()), image, loaded ? &*loaded : nullptr);
   editor.edit("swap part", [&] { editor.project().spine.rig.skins[skin].set(slot, part); });
}

// --- thumbnails ------------------------------------------------------------------------------

const Texture* SkinsPanel::thumbnail(Editor& editor, const std::string& image)
{
   auto it = _thumbnails.find(image);
   if (it == _thumbnails.end())
   {
      Texture texture(Texture::Filter::Smooth);
      if (const auto loaded = loadPng(editor.project().spine.imagesFolder / (image + ".png")))
      {
         texture.upload(*loaded);
      }
      it = _thumbnails.emplace(image, std::move(texture)).first;
   }
   return it->second.isEmpty() ? nullptr : &it->second;
}

// Draws the image fitted into a square, on a faint backdrop so transparent parts show.
void SkinsPanel::drawThumbnail(Editor& editor, const std::string& image, ImVec2 topLeft, float size)
{
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(topLeft, {topLeft.x + size, topLeft.y + size}, theme::color(theme::colors().fieldBackground), theme::px(3));
   const Texture* texture = thumbnail(editor, image);
   if (texture == nullptr)
   {
      return;
   }
   const float fit = size / static_cast<float>(std::max(texture->width(), texture->height()));
   const ImVec2 extent{texture->width() * fit, texture->height() * fit};
   const ImVec2 corner{topLeft.x + (size - extent.x) * 0.5f, topLeft.y + (size - extent.y) * 0.5f};
   draw->AddImage(texture->id(), corner, {corner.x + extent.x, corner.y + extent.y});
}
