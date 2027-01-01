#include "core/smooth_frames.h"

#include <algorithm>
#include <cmath>

#include "core/parallel.h"
#include "core/physics.h"
#include "core/rasterizer.h"

namespace
{
// Enough samples per pixel for clean edges and for shrinking the art to a quarter.
constexpr int smoothSamplesPerAxis = 4;
// A quarter of the samples: edges a little softer, four times quicker.
constexpr int draftSamplesPerAxis = 2;
// Transparent pixels around the art, so the soft edges are never cut.
constexpr int borderPixels = 2;

RenderOptions smoothOptions(const Project& project, const Affine& view, int skin)
{
   RenderOptions options;
   options.view = view;
   options.hiddenSlot = project.markerSlot();
   options.skin = skin;
   options.samplesPerAxis = smoothSamplesPerAxis;
   return options;
}

ImageLookup projectImages(const Project& project)
{
   return [&project](const std::string& name) { return project.image(name); };
}

Image renderPoseOnCanvas(const Project& project, const Pose& pose, const SmoothFraming& framing, const RenderOptions& options)
{
   Image canvas(framing.width, framing.height);
   renderPose(project.spine.rig, pose, solveWorld(project.spine.rig, pose, options.skin), projectImages(project), options, canvas);
   return canvas;
}
}  // namespace

SmoothFraming frameAnimation(const Project& project, const Animation& animation, int skin, double scale)
{
   return frameAnimations(project, {&animation}, skin, scale);
}

SmoothFraming frameAnimations(const Project& project, const std::vector<const Animation*>& animations, int skin, double scale)
{
   Affine scaled;
   scaled.a = scale;
   scaled.d = -scale;
   const RenderOptions options = smoothOptions(project, scaled, skin);
   std::optional<CanvasBounds> all;
   for (const Animation* animation : animations)
   {
      for (const Pose& pose : framePoses(project.spine.rig, *animation))
      {
         const auto bounds =
            drawnBounds(project.spine.rig, pose, solveWorld(project.spine.rig, pose, skin), projectImages(project), options);
         if (bounds)
         {
            all = all ? united(*all, *bounds) : *bounds;
         }
      }
   }
   if (!all)
   {
      return {scaled, 1, 1};
   }
   const double left = std::floor(all->minX) - borderPixels;
   const double top = std::floor(all->minY) - borderPixels;
   SmoothFraming framing;
   framing.view = scaled;
   framing.view.tx = -left;
   framing.view.ty = -top;
   framing.width = static_cast<int>(std::ceil(all->maxX) - left) + borderPixels;
   framing.height = static_cast<int>(std::ceil(all->maxY) - top) + borderPixels;
   return framing;
}

CellLayout cellAroundSetupPose(const Project& project)
{
   Animation still;
   still.frameCount = 1;
   still.loopMode = LoopMode::Once;
   const SmoothFraming framing = frameAnimation(project, still, defaultSkin, 1.0);
   const double scale = project.settings.pixel.scale;
   // How far the character reaches from the cell's origin, in sprite pixels.
   const double left = framing.view.tx / scale;
   const double up = framing.view.ty / scale;
   const double right = (framing.width / scale) - left;
   const double down = (framing.height / scale) - up;
   const CellLayout usual;
   const double usualRight = usual.width - usual.origin.x;
   const double usualDown = usual.height - usual.origin.y;
   // Feet on the cell's lower edge are fine: the framing's border reaches just past it.
   constexpr double tolerance = 1.0;
   const bool isInside = (left <= usual.origin.x + tolerance) && (up <= usual.origin.y + tolerance) && (right <= usualRight + tolerance) &&
                         (down <= usualDown + tolerance);
   if (isInside)
   {
      return usual;
   }
   constexpr double roomShare = 0.25;  // of the character's longer side, on every side
   const double room = std::max(framing.width, framing.height) / scale * roomShare;
   CellLayout cell;
   cell.origin = {std::max(usual.origin.x, std::ceil(left + room)), std::max(usual.origin.y, std::ceil(up + room))};
   cell.width = static_cast<int>(cell.origin.x + std::max(usualRight, std::ceil(right + room)));
   cell.height = static_cast<int>(cell.origin.y + std::max(usualDown, std::ceil(down + room)));
   return cell;
}

SmoothFraming scaledFraming(const SmoothFraming& framing, double factor)
{
   Affine scale;
   scale.a = factor;
   scale.d = factor;
   SmoothFraming scaled;
   scaled.view = scale * framing.view;
   scaled.width = std::max(1, static_cast<int>(std::ceil(framing.width * factor)));
   scaled.height = std::max(1, static_cast<int>(std::ceil(framing.height * factor)));
   return scaled;
}

Image renderSmooth(const Project& project, const Pose& pose, const SmoothFraming& framing, int skin, SmoothQuality quality)
{
   RenderOptions options = smoothOptions(project, framing.view, skin);
   if (quality == SmoothQuality::Draft)
   {
      options.samplesPerAxis = draftSamplesPerAxis;
   }
   return renderPoseOnCanvas(project, pose, framing, options);
}

SmoothFrames renderSmoothFrames(const Project& project, const Animation& animation, int skin, double scale)
{
   const SmoothFraming framing = frameAnimation(project, animation, skin, scale);
   // The sway is simulated first, in order; then the frames are independent and render side by
   // side. Each frame is drawn in one pass: the frames already keep every core busy.
   const std::vector<Pose> poses = framePoses(project.spine.rig, animation);
   RenderOptions options = smoothOptions(project, framing.view, skin);
   options.isSplitIntoBands = false;
   std::vector<Image> rendered(poses.size());
   runInParallel(
      static_cast<int>(poses.size()), [&](int frame) { rendered[frame] = renderPoseOnCanvas(project, poses[frame], framing, options); }
   );
   SmoothFrames result;
   result.frameMilliseconds = animation.frameMilliseconds;
   for (int frame : animation.playbackFrames())
   {
      result.frames.push_back(rendered[frame]);
   }
   return result;
}
