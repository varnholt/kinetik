#pragma once

#include <map>
#include <string>
#include <vector>

#include "editor/panel.h"
#include "editor/texture.h"

class Editor;

// Skins: whole sets of parts swapped at once (outfits, team colours, variants). One click shows
// a skin on the stage and in the previews; any part can get its own image in a skin, and parts
// a skin leaves alone show the default skin's image.
class SkinsPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Left;
   }

   static constexpr const char* windowName = "Skins";

   void draw(Editor& editor) override;

   // Adds an empty skin (or a copy of the shown one) and shows it.
   void addSkin(Editor& editor, bool copyShown);

private:
   static constexpr int notRenaming = -2;  // matches no skin; -1 is the default skin

   void drawSkinList(Editor& editor);
   void drawSkinRow(Editor& editor, int skin);
   void drawRenameField(Editor& editor, int skin);
   void drawParts(Editor& editor, int skin);
   void drawPartRow(Editor& editor, int skin, int slot, const std::string& name);
   void drawImagePicker(Editor& editor, int skin, int slot, const std::string& name);
   void deleteSkin(Editor& editor, int skin);
   void swapImage(Editor& editor, int skin, int slot, const std::string& name, const std::string& image);

   // A small picture of an image of the images folder, loaded on first use.
   const Texture* thumbnail(Editor& editor, const std::string& image);
   void drawThumbnail(Editor& editor, const std::string& image, ImVec2 topLeft, float size);

   std::map<std::string, Texture> _thumbnails;
   std::vector<std::string> _folderImages;  // read again each time a picker opens
   int _renamedSkin = notRenaming;          // the skin whose name is being typed
   char _renameBuffer[128] = {};
   char _filter[128] = {};  // narrows the images of the picker
};
