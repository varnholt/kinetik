#include "exporters/texture_atlas.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <sstream>

namespace
{
// Spreading colour into the transparent pixels next to the parts keeps dark fringes away when a
// game draws them with linear filtering.
constexpr int bleedSteps = 2;

struct Box
{
   int x = 0;
   int y = 0;
   int width = 0;
   int height = 0;

   int right() const
   {
      return x + width;
   }

   int bottom() const
   {
      return y + height;
   }

   bool contains(const Box& other) const
   {
      return (other.x >= x) && (other.y >= y) && (other.right() <= right()) && (other.bottom() <= bottom());
   }

   bool overlaps(const Box& other) const
   {
      return (other.x < right()) && (other.right() > x) && (other.y < bottom()) && (other.bottom() > y);
   }
};

struct Placement
{
   int x = 0;
   int y = 0;
   bool isRotated = false;
};

// Free space of one page as overlapping boxes ("maximal rectangles"); a part goes where it
// leaves the least space on its shorter side.
class PageSpace
{
public:
   PageSpace(int width, int height) : _free{{0, 0, width, height}}
   {
   }

   std::optional<Placement> place(int width, int height, bool mayRotate)
   {
      std::optional<Placement> best;
      int bestFit = std::numeric_limits<int>::max();
      for (const Box& space : _free)
      {
         consider(space, width, height, false, best, bestFit);
         if (mayRotate)
         {
            consider(space, height, width, true, best, bestFit);
         }
      }
      if (best)
      {
         const Box used{best->x, best->y, best->isRotated ? height : width, best->isRotated ? width : height};
         split(used);
      }
      return best;
   }

private:
   static void consider(const Box& space, int width, int height, bool isRotated, std::optional<Placement>& best, int& bestFit)
   {
      if ((width > space.width) || (height > space.height))
      {
         return;
      }
      const int fit = std::min(space.width - width, space.height - height);
      if (fit < bestFit)
      {
         bestFit = fit;
         best = Placement{space.x, space.y, isRotated};
      }
   }

   void split(const Box& used)
   {
      std::vector<Box> next;
      for (const Box& space : _free)
      {
         if (!space.overlaps(used))
         {
            next.push_back(space);
            continue;
         }
         if (used.x > space.x)
         {
            next.push_back({space.x, space.y, used.x - space.x, space.height});
         }
         if (used.right() < space.right())
         {
            next.push_back({used.right(), space.y, space.right() - used.right(), space.height});
         }
         if (used.y > space.y)
         {
            next.push_back({space.x, space.y, space.width, used.y - space.y});
         }
         if (used.bottom() < space.bottom())
         {
            next.push_back({space.x, used.bottom(), space.width, space.bottom() - used.bottom()});
         }
      }
      // Drop boxes that lie inside another; of two equal boxes the first stays.
      _free.clear();
      for (size_t i = 0; i < next.size(); ++i)
      {
         bool isRedundant = false;
         for (size_t j = 0; (j < next.size()) && !isRedundant; ++j)
         {
            isRedundant = (j != i) && next[j].contains(next[i]) && (!next[i].contains(next[j]) || (j < i));
         }
         if (!isRedundant)
         {
            _free.push_back(next[i]);
         }
      }
   }

   std::vector<Box> _free;
};

// The smallest box holding every visible pixel; a fully transparent image keeps one pixel.
Box visibleBox(const Image& image)
{
   Box box{image.width, image.height, 0, 0};
   int right = 0;
   int bottom = 0;
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         if (image.at(x, y).a == 0)
         {
            continue;
         }
         box.x = std::min(box.x, x);
         box.y = std::min(box.y, y);
         right = std::max(right, x + 1);
         bottom = std::max(bottom, y + 1);
      }
   }
   if (right == 0)
   {
      return {0, 0, 1, 1};
   }
   box.width = right - box.x;
   box.height = bottom - box.y;
   return box;
}

int powerOfTwoAtLeast(int size)
{
   int power = 1;
   while (power < size)
   {
      power *= 2;
   }
   return power;
}

int powerOfTwoAtMost(int size)
{
   int power = 1;
   while (power * 2 <= size)
   {
      power *= 2;
   }
   return power;
}

int pageSide(int used, const AtlasSettings& settings)
{
   return settings.powerOfTwo ? powerOfTwoAtLeast(used) : used;
}

// A part waiting for its place: its trimmed pixels and where they were in the image.
struct Part
{
   const NamedImage* source = nullptr;
   Box visible;
};

void copyRegion(const Image& source, const Box& visible, const AtlasRegion& region, Image& page)
{
   for (int y = 0; y < visible.height; ++y)
   {
      for (int x = 0; x < visible.width; ++x)
      {
         const Rgba& pixel = source.at(visible.x + x, visible.y + y);
         if (region.isRotated)
         {
            // A quarter turn counter-clockwise: the top-right corner goes to the top-left.
            page.at(region.x + y, region.y + (visible.width - 1 - x)) = pixel;
         }
         else
         {
            page.at(region.x + x, region.y + y) = pixel;
         }
      }
   }
}

void bleedColour(Image& page)
{
   for (int step = 0; step < bleedSteps; ++step)
   {
      const Image before = page;
      for (int y = 0; y < page.height; ++y)
      {
         for (int x = 0; x < page.width; ++x)
         {
            Rgba& pixel = page.at(x, y);
            if ((pixel.a != 0) || (pixel.r != 0) || (pixel.g != 0) || (pixel.b != 0))
            {
               continue;
            }
            for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
            {
               const int nx = x + dx;
               const int ny = y + dy;
               if ((nx < 0) || (ny < 0) || (nx >= page.width) || (ny >= page.height))
               {
                  continue;
               }
               const Rgba& neighbour = before.at(nx, ny);
               if ((neighbour.r != 0) || (neighbour.g != 0) || (neighbour.b != 0))
               {
                  pixel = {neighbour.r, neighbour.g, neighbour.b, 0};
                  break;
               }
            }
         }
      }
   }
}
}  // namespace

namespace
{
// Where every part went, with pages of a given size.
struct Layout
{
   std::vector<int> pageOf;
   std::vector<Placement> placements;
   std::vector<Box> extents;  // the used area of each page, padding included
};

// Places the parts one after another onto pages of free space `width` x `height`; a part that
// fits on no page starts a new one, as large as it needs.
Layout layOut(const std::vector<Part>& parts, int width, int height, int padding, bool mayRotate)
{
   std::vector<PageSpace> spaces;
   Layout layout;
   for (const Part& part : parts)
   {
      const int partWidth = part.visible.width + padding;
      const int partHeight = part.visible.height + padding;
      std::optional<Placement> placement;
      size_t page = 0;
      for (; (page < spaces.size()) && !placement; ++page)
      {
         placement = spaces[page].place(partWidth, partHeight, mayRotate);
      }
      if (placement)
      {
         --page;
      }
      else
      {
         spaces.emplace_back(std::max(width, partWidth), std::max(height, partHeight));
         layout.extents.push_back({});
         placement = spaces.back().place(partWidth, partHeight, mayRotate);
      }
      const int placedWidth = placement->isRotated ? partHeight : partWidth;
      const int placedHeight = placement->isRotated ? partWidth : partHeight;
      Box& extent = layout.extents[page];
      extent.width = std::max(extent.width, placement->x + placedWidth + padding);
      extent.height = std::max(extent.height, placement->y + placedHeight + padding);
      layout.pageOf.push_back(static_cast<int>(page));
      layout.placements.push_back(*placement);
   }
   return layout;
}

int paddingOf(const AtlasSettings& settings)
{
   return std::max(0, settings.padding);
}

int largestPageSide(const AtlasSettings& settings)
{
   return settings.powerOfTwo ? powerOfTwoAtMost(settings.maxPageSize) : settings.maxPageSize;
}

int pageArea(const Box& extent, const AtlasSettings& settings)
{
   return pageSide(extent.width, settings) * pageSide(extent.height, settings);
}

// Tries page widths from narrow to the largest and keeps the smallest single page; when every
// part does not fit on one page, fills pages of the largest size.
Layout bestLayout(const std::vector<Part>& parts, const AtlasSettings& settings)
{
   constexpr int widthSteps = 32;
   const int maxSide = largestPageSide(settings);
   const int padding = paddingOf(settings);
   const bool mayRotate = settings.rotate;
   Layout best = layOut(parts, maxSide - padding, maxSide - padding, padding, mayRotate);
   if (best.extents.size() != 1)
   {
      return best;
   }
   for (int step = 1; step < widthSteps; ++step)
   {
      const int width = (maxSide * step) / widthSteps;
      if (width <= padding)
      {
         continue;
      }
      Layout candidate = layOut(parts, width - padding, maxSide - padding, padding, mayRotate);
      const bool isOnePage =
         (candidate.extents.size() == 1) && (candidate.extents[0].width <= maxSide) && (candidate.extents[0].height <= maxSide);
      if (isOnePage && (pageArea(candidate.extents[0], settings) < pageArea(best.extents[0], settings)))
      {
         best = std::move(candidate);
      }
   }
   return best;
}
}  // namespace

TextureAtlas packAtlas(const std::vector<NamedImage>& images, const AtlasSettings& settings)
{
   const int padding = paddingOf(settings);
   std::vector<Part> parts;
   for (const NamedImage& named : images)
   {
      if ((named.image == nullptr) || named.image->isEmpty())
      {
         continue;
      }
      const bool isTrimmed = settings.trim && named.mayTrim;
      parts.push_back({&named, isTrimmed ? visibleBox(*named.image) : Box{0, 0, named.image->width, named.image->height}});
   }
   // Big parts first: they are the hardest to place.
   std::ranges::stable_sort(
      parts,
      [](const Part& l, const Part& r) { return std::max(l.visible.width, l.visible.height) > std::max(r.visible.width, r.visible.height); }
   );

   // Every part carries its padding on its right and bottom and sits `padding` in from the
   // page's top-left corner, so the free space of a page is `padding` smaller than the page.
   const Layout layout = bestLayout(parts, settings);
   TextureAtlas atlas;
   for (const Box& extent : layout.extents)
   {
      atlas.pages.emplace_back(pageSide(extent.width, settings), pageSide(extent.height, settings));
   }
   for (size_t i = 0; i < parts.size(); ++i)
   {
      const Part& part = parts[i];
      AtlasRegion region;
      region.name = part.source->name;
      region.page = layout.pageOf[i];
      region.x = layout.placements[i].x + padding;
      region.y = layout.placements[i].y + padding;
      region.width = part.visible.width;
      region.height = part.visible.height;
      region.trimmedLeft = part.visible.x;
      region.trimmedBottom = part.source->image->height - part.visible.bottom();
      region.originalWidth = part.source->image->width;
      region.originalHeight = part.source->image->height;
      region.isRotated = layout.placements[i].isRotated;
      copyRegion(*part.source->image, part.visible, region, atlas.pages[region.page]);
      atlas.regions.push_back(region);
   }
   for (Image& page : atlas.pages)
   {
      bleedColour(page);
   }
   return atlas;
}

std::string atlasText(const TextureAtlas& atlas, const std::vector<std::string>& pageFiles)
{
   std::ostringstream text;
   for (size_t page = 0; page < atlas.pages.size(); ++page)
   {
      if (page > 0)
      {
         text << '\n';
      }
      text << pageFiles[page] << '\n';
      text << "size:" << atlas.pages[page].width << ',' << atlas.pages[page].height << '\n';
      text << "filter:Linear,Linear\n";
      for (const AtlasRegion& region : atlas.regions)
      {
         if (region.page != static_cast<int>(page))
         {
            continue;
         }
         text << region.name << '\n';
         text << "bounds:" << region.x << ',' << region.y << ',' << region.width << ',' << region.height << '\n';
         const bool isTrimmed = (region.width != region.originalWidth) || (region.height != region.originalHeight);
         if (isTrimmed)
         {
            text << "offsets:" << region.trimmedLeft << ',' << region.trimmedBottom << ',' << region.originalWidth << ','
                 << region.originalHeight << '\n';
         }
         if (region.isRotated)
         {
            text << "rotate:90\n";
         }
      }
   }
   return text.str();
}
