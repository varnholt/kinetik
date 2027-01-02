#pragma once

#include <map>
#include <string>

#include <imgui.h>

#include "core/affine.h"
#include "editor/mesh_tools.h"
#include "editor/texture.h"

class Editor;
struct Image;

// How rig space (y up) maps onto the screen in the stage.
struct StageView
{
   Affine view;  // rig space to canvas pixels
   ImVec2 origin;
   float zoom = 1;

   ImVec2 toScreen(Vec2 rigPoint) const;
   Vec2 toRig(ImVec2 screen) const;
};

// How near the mouse has to be to a picked bone's joint and to its end to grab them, in
// unscaled pixels. Both shrink with a short bone, so a tiny part such as a hand can still be
// dragged by its picture between them.
struct HandleReach
{
   float joint = 0;
   float tip = 0;
};

HandleReach handleReach(float boneLength);

// The stage in Rig mode: the parts drawn as they are placed, with their joints and bones, and
// the mouse gestures that build the character. Arrange: drag a part to move it, its dot to
// place its joint, the end of its bone to turn it; drop a loose part onto the part it hangs
// from. Drag the root's cross to move the root; the character stays. Bones: drag to draw a bone
// from a joint. Mesh and Weights: see MeshTools.
class RigStage
{
public:
   void draw(Editor& editor, const StageView& stage, ImDrawList* draw);
   void handleMouse(Editor& editor, const StageView& stage, bool isCanvasHovered);
   void handleNudges(Editor& editor);
   // Picks the part at `screen`, or the bone there when no part is; returns false if neither is.
   bool selectAt(Editor& editor, const StageView& stage, ImVec2 screen);

private:
   enum class DragKind
   {
      None,
      MovePart,
      MovePivot,
      TurnBone,
      DrawBone
   };

   struct Drag
   {
      DragKind kind = DragKind::None;
      int bone = -1;
      bool hasMoved = false;
      Vec2 startMouse;
      Vec2 startOrigin;
      Vec2 mouse;
   };

   void drawParts(Editor& editor, const StageView& stage, ImDrawList* draw);
   void drawPartOutline(Editor& editor, const StageView& stage, ImDrawList* draw, int slot, ImU32 color, float width);
   void drawBones(Editor& editor, const StageView& stage, ImDrawList* draw);
   void drawSelectedHandles(Editor& editor, const StageView& stage, ImDrawList* draw);
   void drawDragHint(Editor& editor, const StageView& stage, ImDrawList* draw);
   void startDrag(Editor& editor, const StageView& stage);
   void continueDrag(Editor& editor, Vec2 mouse);
   void finishDrag(Editor& editor, const StageView& stage);
   void attachLoosePart(Editor& editor, const StageView& stage);
   const Texture* textureOf(const std::string& imageName, const Image& image);
   // The front-most part whose picture (not its transparent pixels) is at `screen`, leaving out
   // the parts on `skippedBone` and below it.
   int partAt(Editor& editor, const StageView& stage, ImVec2 screen, int skippedBone = -1) const;
   int boneAt(Editor& editor, const StageView& stage, ImVec2 screen) const;
   // The part a loose part's joint is dropped on, which it would hang from; -1 if none.
   int attachTarget(Editor& editor, const StageView& stage) const;

   struct UploadedImage
   {
      Texture texture;
      const void* pixels = nullptr;  // the image the texture was made from, to notice reloads
   };

   std::map<std::string, UploadedImage> _textures;
   MeshTools _meshTools;
   Drag _drag;
   int _hoverPart = -1;
   int _hoverBone = -1;
};
