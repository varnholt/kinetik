#include "core/stale_frames.h"

std::vector<int> staleFrames(const std::vector<std::optional<Pose>>& drawnFrom, const std::vector<Pose>& current)
{
   std::vector<int> stale;
   for (size_t frame = 0; frame < current.size(); ++frame)
   {
      const bool isDrawn = (frame < drawnFrom.size()) && drawnFrom[frame].has_value();
      if (!isDrawn || (*drawnFrom[frame] != current[frame]))
      {
         stale.push_back(static_cast<int>(frame));
      }
   }
   return stale;
}
