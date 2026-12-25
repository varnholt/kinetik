#include "exporters/frame_strip.h"

#include "pixel/frame_renderer.h"

PackedSheet packRows(const std::vector<SheetRow>& rows)
{
   int width = 0;
   int height = 0;
   PackedSheet sheet;
   for (const SheetRow& row : rows)
   {
      width = std::max(width, static_cast<int>(row.frames.size()) * row.cell.width);
      sheet.rowY.push_back(height);
      height += row.cell.height;
   }
   sheet.image = Image(width, height);
   for (size_t r = 0; r < rows.size(); ++r)
   {
      for (size_t f = 0; f < rows[r].frames.size(); ++f)
      {
         blit(rows[r].frames[f], sheet.image, static_cast<int>(f) * rows[r].cell.width, sheet.rowY[r]);
      }
   }
   return sheet;
}

std::vector<SheetRow> buildSheetRows(
   const Project& project,
   const std::vector<const Animation*>& animations,
   int skin,
   const std::function<void()>& onAnimationDrawn
)
{
   const ExportSettings& e = project.settings.exports;
   std::vector<SheetRow> rows;
   for (const Animation* animation : animations)
   {
      const SpriteFrames sprites = renderAnimationSprites(project, *animation, skin, e.mergeIdenticalFrames);
      if (onAnimationDrawn)
      {
         onAnimationDrawn();
      }
      SheetRow drawn;
      drawn.name = e.namePrefix + animation->name;
      drawn.frames = sprites.frames;
      drawn.durationsMs = sprites.durationsMs;
      drawn.metadata = sprites.metadata;
      drawn.cell = project.cellOf(animation);
      drawn.loopMode = animation->loopMode;
      if (!e.bothDirections)
      {
         rows.push_back(drawn);
         continue;
      }
      SheetRow mirrored = drawn;
      for (Image& frame : mirrored.frames)
      {
         frame = mirroredHorizontally(frame);
      }
      for (FrameMetadata& metadata : mirrored.metadata)
      {
         metadata = mirroredMetadata(metadata, drawn.cell.width);
      }
      mirrored.cell.origin.x = drawn.cell.width - drawn.cell.origin.x;
      SheetRow& right = animation->facesRight ? drawn : mirrored;
      SheetRow& left = animation->facesRight ? mirrored : drawn;
      right.name += "_r";
      left.name += "_l";
      rows.push_back(right);
      rows.push_back(left);
   }
   return rows;
}
