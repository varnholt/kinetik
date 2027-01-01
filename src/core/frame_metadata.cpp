#include "core/frame_metadata.h"

#include <cmath>

#include "core/hitboxes.h"
#include "core/physics.h"

namespace
{
// Hitbox corners are written with two decimals of a sprite pixel.
constexpr double pointRounding = 100.0;

double rounded(double value)
{
   return std::round(value * pointRounding) / pointRounding;
}
}  // namespace

FrameMetadata frameMetadata(const Project& project, const Animation& animation, int frame)
{
   return frameMetadata(project, animation, frame, framePose(project.spine.rig, animation, frame));
}

FrameMetadata frameMetadata(const Project& project, const Animation& animation, int frame, const Pose& pose)
{
   const Rig& rig = project.spine.rig;
   FrameMetadata metadata;
   for (const auto& [event, keys] : animation.events)
   {
      for (const auto& key : keys)
      {
         if ((key.frame == frame) && (event < static_cast<int>(rig.events.size())))
         {
            metadata.events.push_back({rig.events[event].name, key.value});
         }
      }
   }

   const Affine view = project.canvasView(project.cellOf(&animation));
   const double scale = project.settings.pixel.scale;
   for (const PlacedOutline& hitbox : visibleHitboxes(rig, pose, solveWorld(rig, pose)))
   {
      FrameHitbox placed{hitbox.name, {}};
      for (const Vec2& point : hitbox.points)
      {
         const Vec2 canvas = view.apply(point);
         placed.points.push_back({rounded(canvas.x / scale), rounded(canvas.y / scale)});
      }
      metadata.hitboxes.push_back(std::move(placed));
   }
   return metadata;
}

FrameMetadata mirroredMetadata(const FrameMetadata& metadata, int cellWidth)
{
   FrameMetadata mirrored = metadata;
   for (FrameHitbox& hitbox : mirrored.hitboxes)
   {
      for (Vec2& point : hitbox.points)
      {
         point.x = cellWidth - point.x;
      }
   }
   return mirrored;
}
