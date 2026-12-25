#pragma once

#include <filesystem>
#include <string>

#include "core/image.h"
#include "core/layered_image.h"
#include "editor/panel.h"
#include "editor/texture.h"
#include "motion/auto_rig.h"

class Editor;

// What the Auto-rig dialog hands the editor to build: the layers to bring in (none when the
// project's own parts are rigged), the bones for them, and the part they replace, if any.
struct AutoRigPlan
{
   std::filesystem::path source;  // the picture or layered file; empty: the project's own parts
   bool isLayeredFile = false;    // the source is kept, so saving it again updates the parts
   LayeredImage drawing;
   RigProposal proposal;
   int replacedPart = -1;  // a project's single picture part that the cut parts replace
   bool bends = false;     // the whole picture becomes one mesh that bends with the bones
};

// The Auto-rig dialog: shows the bones and parts Kinetik suggests for a character picture over
// the picture itself, lets the artist cut the picture into parts or keep it whole, and builds it.
class AutoRigDialog : public Panel
{
public:
   static constexpr const char* windowName = "Auto-rig";

   const char* title() const override
   {
      return windowName;
   }
   bool needsProject() const override
   {
      return false;
   }

   // A picture (PNG) or layered drawing (PSD, Aseprite) to rig.
   void openPicture(const std::filesystem::path& picture);
   // Asks for the picture's path in the dialog, where there is no system file dialog.
   void askForPicture();
   // The open project's parts: those from a layered drawing, or its one picture.
   void openProjectParts(Editor& editor);
   void draw(Editor& editor) override;

private:
   void reset();
   void suggestForPicture();
   void updatePreview();
   void cropToDrawing();
   void drawPreview(float height);
   void drawButtons(Editor& editor);
   AutoRigPlan plan() const;

   bool _openRequested = false;
   bool _isAskingForPath = false;
   bool _showedPreview = false;  // the window was last sized for the preview
   char _path[1024] = {};
   std::string _problem;    // why there is nothing to rig
   AutoRigPlan _base;       // for a flat picture: the proposal before cutting
   Image _picture;          // the flat picture, when there is one
   std::string _wholeName;  // the part the picture is when kept whole
   LayeredImage _cut;       // the picture cut along the bones
   enum class Pieces
   {
      Cut,   // parts cut along the bones
      Bend,  // one picture that bends with the bones (a mesh)
      Whole  // one stiff picture
   };
   Pieces _pieces = Pieces::Cut;
   Image _preview;
   Vec2 _previewOrigin;  // the drawing's pixel at the preview's top left
   Texture _texture;
};
