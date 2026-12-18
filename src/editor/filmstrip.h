#pragma once

#include <optional>
#include <vector>

#include <imgui.h>

#include "core/image.h"
#include "core/pose.h"
#include "core/project.h"
#include "editor/texture.h"

class Editor;

// Small pictures of the frames of the selected animation, for the timeline. They are drawn at
// their own small size, a few per editor frame and only while nothing is changing, and only for
// frames whose pose changed since their picture was drawn; anything else that changes the look of
// every frame (the rig, a part image, the skin, the cell, the pixel settings) redraws them all.
class Filmstrip
{
public:
   // Brings the pictures up to date with the editor, within a small time budget.
   void update(Editor& editor);

   // The picture of `frame`, or null while it is not drawn yet.
   const Texture* picture(int frame) const;

   // The part of the pictures the figure covers, as texture coordinates, and its width over height.
   ImVec2 uvMin() const
   {
      return _uvMin;
   }

   ImVec2 uvMax() const
   {
      return _uvMax;
   }

   float aspect() const
   {
      return _aspect;
   }

private:
   // What every picture depends on besides its own pose.
   struct Look
   {
      int animation = -1;
      int skin = 0;
      CellLayout cell;
      Rig rig;
      PartImages images;
      bool isPixelArt = false;
      int pixelScale = 0;
      ShrinkSettings shrink;
      std::vector<Rgba> palette;
      bool operator==(const Look&) const = default;
   };

   // Pixels of a picture, inclusive.
   struct Bounds
   {
      int minX = 0;
      int minY = 0;
      int maxX = 0;
      int maxY = 0;
   };

   static Look lookOf(Editor& editor);
   static std::optional<Bounds> coveredArea(const Image& image);
   Image draw(Editor& editor, const Pose& pose) const;
   void findFigure();

   Look _look;
   uint64_t _checkedRevision = 0;
   std::vector<Pose> _poses;                     // of every frame, as they are now
   std::vector<std::optional<Pose>> _drawnFrom;  // the pose each picture shows
   std::vector<int> _stale;                      // frames to draw, nearest to the playhead first
   std::vector<Image> _images;
   std::vector<Texture> _textures;
   std::vector<std::optional<Bounds>> _figures;  // the area each picture covers
   ImVec2 _uvMin{0, 0};
   ImVec2 _uvMax{1, 1};
   float _aspect = 1;
};
