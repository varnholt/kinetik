#include "pixel/frame_renderer.h"

#include <algorithm>
#include <cmath>

#include "core/physics.h"
#include "core/rasterizer.h"
#include "pixel/shrinker.h"

namespace
{
// Draws `pose` into a canvas of `width` x `height` through `view` (rig space to canvas pixels).
Image renderThroughView(const Project& project, const Pose& pose, const Affine& view, int width, int height, int skin, int hiddenSlot)
{
   Image canvas(width, height);
   RenderOptions options;
   options.view = view;
   options.hiddenSlot = hiddenSlot;
   options.skin = skin;
   const WorldPose world = solveWorld(project.spine.rig, pose, skin);
   renderPose(project.spine.rig, pose, world, [&project](const std::string& name) { return project.image(name); }, options, canvas);
   return canvas;
}
}  // namespace

Image renderLarge(const Project& project, const Pose& pose, const CellLayout& cell, int skin, bool showMarker)
{
   const int scale = project.settings.pixel.scale;
   const int hiddenSlot = showMarker ? -1 : project.markerSlot();
   return renderThroughView(project, pose, project.canvasView(cell), cell.width * scale, cell.height * scale, skin, hiddenSlot);
}

Image renderLargeReduced(const Project& project, const Pose& pose, const CellLayout& cell, int skin, int reduction)
{
   const int scale = project.settings.pixel.scale;
   Affine shrink;
   shrink.a = 1.0 / reduction;
   shrink.d = 1.0 / reduction;
   const int width = std::max(1, cell.width * scale / reduction);
   const int height = std::max(1, cell.height * scale / reduction);
   return renderThroughView(project, pose, shrink * project.canvasView(cell), width, height, skin, project.markerSlot());
}

Image shrinkLargeToSprite(const Project& project, const Image& large)
{
   ShrinkSettings shrink = project.settings.pixel.shrink;
   shrink.scale = project.settings.pixel.scale;
   return shrinkToSprite(large, project.palette, shrink);
}

Image renderSprite(const Project& project, const Pose& pose, const CellLayout& cell, int skin)
{
   return shrinkLargeToSprite(project, renderLarge(project, pose, cell, skin));
}

CellArea figureInCell(const Project& project, const SmoothFraming& framing, const CellLayout& cell)
{
   // The framing's canvas corners, through rig space, onto the cell's large canvas.
   const Affine toLarge = project.canvasView(cell) * framing.view.inverse();
   const Vec2 first = toLarge.apply({0, 0});
   const Vec2 second = toLarge.apply({static_cast<double>(framing.width), static_cast<double>(framing.height)});
   const double scale = project.settings.pixel.scale;
   constexpr int outline = 1;
   const int left = std::max(0, static_cast<int>(std::floor(std::min(first.x, second.x) / scale)) - outline);
   const int top = std::max(0, static_cast<int>(std::floor(std::min(first.y, second.y) / scale)) - outline);
   const int right = std::min(cell.width, static_cast<int>(std::ceil(std::max(first.x, second.x) / scale)) + outline);
   const int bottom = std::min(cell.height, static_cast<int>(std::ceil(std::max(first.y, second.y) / scale)) + outline);
   if ((right <= left) || (bottom <= top))
   {
      return {0, 0, cell.width, cell.height};
   }
   return {left, top, right - left, bottom - top};
}

SpriteFrames renderAnimationSprites(const Project& project, const Animation& animation, int skin, bool mergeIdentical)
{
   const CellLayout cell = project.cellOf(&animation);
   const int frameMs = static_cast<int>(std::lround(animation.frameMilliseconds));
   std::vector<Image> unique(animation.frameCount);
   std::vector<FrameMetadata> metadata(animation.frameCount);
   const std::vector<Pose> poses = framePoses(project.spine.rig, animation);
   SpriteFrames result;
   for (int frame : animation.playbackFrames())
   {
      if (unique[frame].isEmpty())
      {
         unique[frame] = renderSprite(project, poses[frame], cell, skin);
         metadata[frame] = frameMetadata(project, animation, frame, poses[frame]);
      }
      const Image& image = unique[frame];
      const bool canMerge = !result.frames.empty() && (result.frames.back().pixels == image.pixels) && metadata[frame].events.empty() &&
                            (result.metadata.back().hitboxes == metadata[frame].hitboxes);
      if (mergeIdentical && canMerge)
      {
         result.durationsMs.back() += frameMs;
         continue;
      }
      result.frames.push_back(image);
      result.durationsMs.push_back(frameMs);
      result.sourceFrames.push_back(frame);
      result.metadata.push_back(metadata[frame]);
   }
   return result;
}

namespace
{
// The animations a mix plays; the first one's cell frames the mix.
std::vector<const Animation*> mixAnimations(const Project& project, const MixSetup& mix)
{
   const std::vector<Animation>& animations = project.spine.animations;
   std::vector<const Animation*> used;
   for (const MixTrack& track : mix.tracks)
   {
      for (const MixStep& step : track.steps)
      {
         if ((step.animation >= 0) && (step.animation < static_cast<int>(animations.size())))
         {
            used.push_back(&animations[step.animation]);
         }
      }
   }
   return used;
}

void appendFrame(SpriteFrames& sprites, Image image, int durationMs, int sourceFrame, bool mergeIdentical)
{
   if (mergeIdentical && !sprites.frames.empty() && (sprites.frames.back().pixels == image.pixels))
   {
      sprites.durationsMs.back() += durationMs;
      return;
   }
   sprites.frames.push_back(std::move(image));
   sprites.durationsMs.push_back(durationMs);
   sprites.sourceFrames.push_back(sourceFrame);
}
}  // namespace

SpriteFrames renderMixSprites(const Project& project, const MixSetup& mix, int skin, bool mergeIdentical)
{
   const std::vector<const Animation*> used = mixAnimations(project, mix);
   SpriteFrames result;
   if (used.empty() || (mix.speed <= 0.0))
   {
      return result;
   }
   const auto shortest = std::ranges::min_element(used, {}, &Animation::frameMilliseconds);
   const double stepSeconds = (*shortest)->frameMilliseconds / millisecondsPerSecond;
   const double length = mixSeconds(project.spine.animations, mix.tracks);
   // A frame that would start only a rounding error before the end is the start again.
   constexpr double endTolerance = 1e-6;
   const int count = std::max(1, static_cast<int>(std::ceil((length / stepSeconds) - endTolerance)));
   const int durationMs = std::max(1, static_cast<int>(std::lround((*shortest)->frameMilliseconds / mix.speed)));
   const CellLayout cell = project.cellOf(used.front());
   // One round first, so the sway at the GIF's end flows into its start as the mix repeats.
   MixPlayer player(project.spine.rig, project.spine.animations, mix.tracks);
   player.poseAt(length);
   for (int i = 0; i < count; ++i)
   {
      const Pose pose = player.poseAt(i * stepSeconds);
      appendFrame(result, renderSprite(project, pose, cell, skin), durationMs, i, mergeIdentical);
   }
   return result;
}
