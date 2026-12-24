#pragma once

#include <optional>
#include <vector>

#include <imgui.h>

#include "core/mesh.h"

class Editor;
struct StageView;

// Draws a mesh part's picture as its triangles, at `points` on the screen.
void drawMeshPicture(
   ImDrawList* draw,
   ImTextureID texture,
   const Mesh& mesh,
   const std::vector<ImVec2>& points,
   ImU32 tint = IM_COL32_WHITE
);

// Where on the picture (0..1) the mesh drawn at `points` shows `spot`, or nothing off the mesh.
std::optional<Vec2> meshPictureSpot(const Mesh& mesh, const std::vector<Vec2>& points, Vec2 spot);

// Rig mode's tools for the picked part's mesh, on the stage. The mesh tool shows its triangles:
// drag a point to move it, double-click to add one, right-click to remove one. The weight brush
// colours the part by how strongly it follows the brush's bone and paints that.
class MeshTools
{
public:
   void draw(Editor& editor, const StageView& stage, ImDrawList* draw) const;

   // Handles the mouse while it works on the picked part's mesh; returns false when the press
   // is not for the mesh (the stage then picks the part under it).
   bool handleMouse(Editor& editor, const StageView& stage, bool isCanvasHovered);

private:
   int pointAt(Editor& editor, const StageView& stage, ImVec2 screen) const;
   void drawWeights(Editor& editor, const StageView& stage, ImDrawList* draw) const;
   bool handlePoints(Editor& editor, const StageView& stage);
   bool handleBrush(Editor& editor, const StageView& stage);
   void paint(Editor& editor, const StageView& stage);
   void select(Editor& editor, int point) const;
   void pickBone(Editor& editor, const StageView& stage) const;

   int _dragPoint = -1;
   bool _hasMoved = false;
   std::optional<Mesh> _before;  // the mesh as the drag started
   bool _isPainting = false;
};
