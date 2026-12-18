#include "editor/filmstrip.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "core/physics.h"
#include "core/smooth_frames.h"
#include "core/stale_frames.h"
#include "editor/editor.h"
#include "exporters/exporter_registry.h"
#include "pixel/frame_renderer.h"

namespace
{
// Tall enough for the largest filmstrip cell on a high-density screen.
constexpr int pictureHeight = 128;
constexpr double drawBudgetMs = 4.0;

double millisecondsSince(std::chrono::steady_clock::time_point start)
{
   return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

Filmstrip::Look Filmstrip::lookOf(Editor& editor)
{
   const Project& project = editor.project();
   Look look;
   look.animation = editor.animationIndex();
   look.skin = editor.shownSkin();
   look.cell = editor.cell();
   look.rig = project.spine.rig;
   look.images = project.images();
   look.isPixelArt = makesPixelArt(project.settings.exports);
   look.pixelScale = project.settings.pixel.scale;
   look.shrink = project.settings.pixel.shrink;
   look.palette = project.palette.colors();
   return look;
}

void Filmstrip::update(Editor& editor)
{
   const Animation* animation = editor.animation();
   if ((animation == nullptr) || editor.isChanging())
   {
      return;
   }
   const bool mayHaveChanged = (editor.revision() != _checkedRevision) || (editor.animationIndex() != _look.animation) ||
                               (editor.shownSkin() != _look.skin) || (editor.project().images() != _look.images);
   if (mayHaveChanged)
   {
      Look look = lookOf(editor);
      if (look != _look)
      {
         _look = std::move(look);
         _drawnFrom.clear();
      }
      _poses = framePoses(editor.rig(), *animation);
      _drawnFrom.resize(_poses.size());
      _images.resize(_poses.size());
      _textures.resize(_poses.size());
      _figures.resize(_poses.size());
      _stale = staleFrames(_drawnFrom, _poses);
      const int count = static_cast<int>(_poses.size());
      const auto distance = [&editor, count](int f)
      {
         const int straight = std::abs(f - editor.frame());
         return std::min(straight, count - straight);
      };
      std::ranges::sort(_stale, {}, distance);
      _checkedRevision = editor.revision();
   }
   const auto start = std::chrono::steady_clock::now();
   bool isAnyDrawn = false;
   while (!_stale.empty() && (millisecondsSince(start) < drawBudgetMs))
   {
      const int frame = _stale.front();
      _stale.erase(_stale.begin());
      _images[frame] = draw(editor, _poses[frame]);
      _textures[frame].upload(_images[frame]);
      _figures[frame] = coveredArea(_images[frame]);
      _drawnFrom[frame] = _poses[frame];
      isAnyDrawn = true;
   }
   if (isAnyDrawn)
   {
      findFigure();
   }
}

const Texture* Filmstrip::picture(int frame) const
{
   const bool isDrawn = (frame >= 0) && (frame < static_cast<int>(_drawnFrom.size())) && _drawnFrom[frame].has_value();
   return isDrawn ? &_textures[frame] : nullptr;
}

// Pixel art shows the sprites the project makes; smooth art the cell at the pictures' size.
Image Filmstrip::draw(Editor& editor, const Pose& pose) const
{
   const Project& project = editor.project();
   if (_look.isPixelArt)
   {
      return renderSprite(project, pose, _look.cell, _look.skin);
   }
   const SmoothFraming largeCell{project.canvasView(_look.cell), _look.cell.width * _look.pixelScale, _look.cell.height * _look.pixelScale};
   const double factor = std::min(1.0, static_cast<double>(pictureHeight) / std::max(1, largeCell.height));
   return renderSmooth(project, pose, scaledFraming(largeCell, factor), _look.skin);
}

// The area of the cell the drawn pictures cover, so the filmstrip shows the figure large.
void Filmstrip::findFigure()
{
   std::optional<Bounds> figure;
   int width = 1;
   int height = 1;
   for (size_t frame = 0; frame < _images.size(); ++frame)
   {
      if (!_drawnFrom[frame])
      {
         continue;
      }
      width = _images[frame].width;
      height = _images[frame].height;
      if (const std::optional<Bounds>& b = _figures[frame])
      {
         figure =
            figure
               ? Bounds{std::min(figure->minX, b->minX), std::min(figure->minY, b->minY), std::max(figure->maxX, b->maxX), std::max(figure->maxY, b->maxY)}
               : *b;
      }
   }
   if (!figure)
   {
      _uvMin = {0, 0};
      _uvMax = {1, 1};
      _aspect = static_cast<float>(width) / static_cast<float>(height);
      return;
   }
   _uvMin = {static_cast<float>(figure->minX) / width, static_cast<float>(figure->minY) / height};
   _uvMax = {static_cast<float>(figure->maxX + 1) / width, static_cast<float>(figure->maxY + 1) / height};
   _aspect = static_cast<float>(figure->maxX + 1 - figure->minX) / static_cast<float>(figure->maxY + 1 - figure->minY);
}

std::optional<Filmstrip::Bounds> Filmstrip::coveredArea(const Image& image)
{
   std::optional<Bounds> covered;
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         if (image.at(x, y).a == 0)
         {
            continue;
         }
         covered =
            covered ? Bounds{std::min(covered->minX, x), std::min(covered->minY, y), std::max(covered->maxX, x), std::max(covered->maxY, y)}
                    : Bounds{x, y, x, y};
      }
   }
   return covered;
}
