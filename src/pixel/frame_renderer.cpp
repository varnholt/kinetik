#include "pixel/frame_renderer.h"

#include <cmath>

#include "core/rasterizer.h"
#include "pixel/shrinker.h"

Image renderLarge(const Project& project, const Pose& pose, const CellLayout& cell, bool showMarker)
{
   const int scale = project.settings.pixel.scale;
   Image canvas(cell.width * scale, cell.height * scale);
   RenderOptions options;
   options.view = project.canvasView(cell);
   options.hiddenSlot = showMarker ? -1 : project.markerSlot();
   const WorldPose world = solveWorld(project.spine.rig, pose);
   renderPose(project.spine.rig, pose, world, [&project](const std::string& name) { return project.image(name); }, options, canvas);
   return canvas;
}

Image shrinkLargeToSprite(const Project& project, const Image& large)
{
   ShrinkSettings shrink = project.settings.pixel.shrink;
   shrink.scale = project.settings.pixel.scale;
   return shrinkToSprite(large, project.palette, shrink);
}

Image renderSprite(const Project& project, const Pose& pose, const CellLayout& cell)
{
   return shrinkLargeToSprite(project, renderLarge(project, pose, cell));
}

SpriteFrames renderAnimationSprites(const Project& project, const Animation& animation, bool mergeIdentical)
{
   const CellLayout cell = project.cellOf(&animation);
   const int frameMs = static_cast<int>(std::lround(animation.frameMilliseconds));
   std::vector<Image> unique(animation.frameCount);
   SpriteFrames result;
   for (int frame : animation.playbackFrames())
   {
      if (unique[frame].isEmpty())
      {
         unique[frame] = renderSprite(project, samplePose(project.spine.rig, animation, frame), cell);
      }
      const Image& image = unique[frame];
      if (mergeIdentical && !result.frames.empty() && (result.frames.back().pixels == image.pixels))
      {
         result.durationsMs.back() += frameMs;
         continue;
      }
      result.frames.push_back(image);
      result.durationsMs.push_back(frameMs);
      result.sourceFrames.push_back(frame);
   }
   return result;
}
