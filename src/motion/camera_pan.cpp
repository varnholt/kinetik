#include "motion/camera_pan.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace
{
// The background is first looked for in pictures this many times smaller, then in the frames.
constexpr int coarseFactor = 4;
// The furthest the background is looked for between two frames, in the smaller pictures' pixels:
// a quarter of a 320 pixel wide frame, more than a fast pan moves in one frame.
constexpr int coarseReach = 8;
// The search in the frames themselves, around what the smaller pictures found.
constexpr int fineReach = coarseFactor / 2;
// The person's box grows by this share of its size on each side: loose clothes, motion blur.
constexpr double personMargin = 0.25;
// A comparison needs at least this share of the picture to be background.
constexpr double leastBackgroundShare = 0.15;
// A background that never moves further than this from where it started (in frame pixels) was
// filmed by a still camera: what was measured is noise.
constexpr double stillCameraReach = 2.0;
// The best match must be at least this much better (mean grey levels) than the shifts a pixel
// beside it; a plain wall has no texture to follow.
constexpr double leastContrast = 0.5;

struct Gray
{
   int width = 0;
   int height = 0;
   std::vector<float> values;

   float at(int x, int y) const
   {
      return values[static_cast<size_t>(y) * width + x];
   }
};

Gray grayOf(const Image& image)
{
   Gray gray{image.width, image.height, {}};
   gray.values.reserve(image.pixels.size());
   for (const Rgba& p : image.pixels)
   {
      gray.values.push_back(0.299f * p.r + 0.587f * p.g + 0.114f * p.b);
   }
   return gray;
}

Gray shrunk(const Gray& gray, int factor)
{
   Gray small{gray.width / factor, gray.height / factor, {}};
   small.values.reserve(static_cast<size_t>(small.width) * small.height);
   for (int y = 0; y < small.height; ++y)
   {
      for (int x = 0; x < small.width; ++x)
      {
         float sum = 0;
         for (int dy = 0; dy < factor; ++dy)
         {
            for (int dx = 0; dx < factor; ++dx)
            {
               sum += gray.at(x * factor + dx, y * factor + dy);
            }
         }
         small.values.push_back(sum / static_cast<float>(factor * factor));
      }
   }
   return small;
}

struct Box
{
   double left = std::numeric_limits<double>::max();
   double top = std::numeric_limits<double>::max();
   double right = std::numeric_limits<double>::lowest();
   double bottom = std::numeric_limits<double>::lowest();

   bool isEmpty() const
   {
      return left > right;
   }

   void add(Vec2 p)
   {
      left = std::min(left, p.x);
      top = std::min(top, p.y);
      right = std::max(right, p.x);
      bottom = std::max(bottom, p.y);
   }

   bool contains(double x, double y) const
   {
      return (x >= left) && (x <= right) && (y >= top) && (y <= bottom);
   }
};

// The box around the person in two frames, with room for what the joints do not reach.
Box personBox(const BodyFrame& previous, const BodyFrame& next)
{
   Box box;
   for (const BodyFrame* body : {&previous, &next})
   {
      for (const JointSample& joint : body->joints)
      {
         if (isSeen(joint))
         {
            box.add(joint.position);
         }
      }
   }
   if (box.isEmpty())
   {
      return box;
   }
   // a person is tall and thin: the margin follows the longer side, so it reaches past the arms too
   const double margin = std::max(box.right - box.left, box.bottom - box.top) * personMargin;
   return {box.left - margin, box.top - margin, box.right + margin, box.bottom + margin};
}

// Which pixels of a picture `factor` times smaller than the frames show background.
std::vector<uint8_t> backgroundMask(const Gray& gray, const Box& person, int factor)
{
   std::vector<uint8_t> mask(gray.values.size(), 1);
   if (person.isEmpty())
   {
      return mask;
   }
   for (int y = 0; y < gray.height; ++y)
   {
      for (int x = 0; x < gray.width; ++x)
      {
         if (person.contains((x + 0.5) * factor, (y + 0.5) * factor))
         {
            mask[static_cast<size_t>(y) * gray.width + x] = 0;
         }
      }
   }
   return mask;
}

// Compares the background of two pictures for one shift: what shows at p in `previous` shows at
// p + shift in `next`.
class ShiftSearch
{
public:
   ShiftSearch(const Gray& previous, const Gray& next, const std::vector<uint8_t>& mask)
       : _previous(previous),
         _next(next),
         _mask(mask),
         _leastPixels(static_cast<int>(leastBackgroundShare * previous.width * previous.height))
   {
   }

   // The mean difference in grey levels; infinite where too little background overlaps.
   double mismatch(int dx, int dy) const
   {
      double sum = 0;
      int count = 0;
      for (int y = std::max(0, -dy); y < std::min(_previous.height, _previous.height - dy); ++y)
      {
         for (int x = std::max(0, -dx); x < std::min(_previous.width, _previous.width - dx); ++x)
         {
            if (_mask[static_cast<size_t>(y) * _previous.width + x] != 0)
            {
               sum += std::abs(_previous.at(x, y) - _next.at(x + dx, y + dy));
               ++count;
            }
         }
      }
      return (count < _leastPixels) ? std::numeric_limits<double>::infinity() : sum / count;
   }

   struct Best
   {
      int dx = 0;
      int dy = 0;
      double mismatch = std::numeric_limits<double>::infinity();
   };

   Best best(int centreX, int centreY, int reach) const
   {
      Best found;
      for (int dy = centreY - reach; dy <= centreY + reach; ++dy)
      {
         for (int dx = centreX - reach; dx <= centreX + reach; ++dx)
         {
            const double m = mismatch(dx, dy);
            if (m < found.mismatch)
            {
               found = {dx, dy, m};
            }
         }
      }
      return found;
   }

private:
   const Gray& _previous;
   const Gray& _next;
   const std::vector<uint8_t>& _mask;
   int _leastPixels;
};

// Where between three neighbouring shifts the true one lies (-0.5..0.5 from the middle one). The
// mismatch of absolute differences rises like a V from the true shift, so the V is fitted. Along
// an axis where the mismatch hardly rises the background has no texture to follow: nothing.
double subPixel(double before, double at, double after)
{
   const double rise = std::max(before, after) - at;
   if (!std::isfinite(rise) || (rise < leastContrast))
   {
      return std::numeric_limits<double>::quiet_NaN();
   }
   return std::clamp(0.5 * (before - after) / rise, -0.5, 0.5);
}

// How far the background moved from one frame to the next; nothing where it cannot be told.
Vec2 shiftBetween(const Image& previous, const Image& next, const Box& person)
{
   const Gray previousGray = grayOf(previous);
   const Gray nextGray = grayOf(next);
   const Gray previousSmall = shrunk(previousGray, coarseFactor);
   const Gray nextSmall = shrunk(nextGray, coarseFactor);
   const std::vector<uint8_t> smallMask = backgroundMask(previousSmall, person, coarseFactor);
   const ShiftSearch coarse(previousSmall, nextSmall, smallMask);
   const ShiftSearch::Best rough = coarse.best(0, 0, coarseReach);
   if (!std::isfinite(rough.mismatch))
   {
      return {};
   }
   const std::vector<uint8_t> mask = backgroundMask(previousGray, person, 1);
   const ShiftSearch fine(previousGray, nextGray, mask);
   const ShiftSearch::Best found = fine.best(rough.dx * coarseFactor, rough.dy * coarseFactor, fineReach);
   const double left = fine.mismatch(found.dx - 1, found.dy);
   const double right = fine.mismatch(found.dx + 1, found.dy);
   const double up = fine.mismatch(found.dx, found.dy - 1);
   const double down = fine.mismatch(found.dx, found.dy + 1);
   const double alongX = subPixel(left, found.mismatch, right);
   const double alongY = subPixel(up, found.mismatch, down);
   return {std::isnan(alongX) ? 0.0 : found.dx + alongX, std::isnan(alongY) ? 0.0 : found.dy + alongY};
}
}  // namespace

std::vector<Vec2> measureBackgroundShift(const std::vector<Image>& frames, const BodyTrack& track)
{
   std::vector<Vec2> shifts(frames.size());
   double farthest = 0;
   for (size_t i = 1; i < frames.size(); ++i)
   {
      const Box person = (i < track.frames.size()) ? personBox(track.frames[i - 1], track.frames[i]) : Box{};
      const bool isComparable = (frames[i].width == frames[i - 1].width) && (frames[i].height == frames[i - 1].height);
      const Vec2 step = isComparable ? shiftBetween(frames[i - 1], frames[i], person) : Vec2{};
      shifts[i] = shifts[i - 1] + step;
      farthest = std::max(farthest, lengthOf(shifts[i]));
   }
   if (farthest < stillCameraReach)
   {
      std::ranges::fill(shifts, Vec2{});
   }
   return shifts;
}
