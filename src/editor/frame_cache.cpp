#include <chrono>

#include "core/cycle_tools.h"
#include "core/physics.h"
#include "editor/editor.h"
#include "pixel/frame_renderer.h"

// The rendered frames: the one on screen, and the frames around it rendered a few at a time for
// onion skins and the filmstrip.

namespace
{
constexpr double frameCacheBudgetMs = 10.0;

double millisecondsSince(std::chrono::steady_clock::time_point start)
{
   return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

void Editor::invalidateRenders()
{
   _isShownPoseValid = false;
   _isCurrentFrameValid = false;
}

RenderedFrame& Editor::currentFrame()
{
   if (!_isCurrentFrameValid && hasProject())
   {
      renderInto(*_currentFrame, shownPose());
      _isCurrentFrameValid = true;
   }
   return *_currentFrame;
}

void Editor::renderInto(RenderedFrame& rendered, const Pose& shownPose)
{
   rendered.large = renderLarge(*_project, shownPose, cell(), shownSkin());
   rendered.sprite = shrinkLargeToSprite(*_project, rendered.large);
   rendered.largeTexture.upload(rendered.large);
   rendered.spriteTexture.upload(rendered.sprite);
}

const std::vector<Pose>& Editor::swayedFrames()
{
   if ((_swayedRevision != _renderRevision) || (_swayedAnimation != _animationIndex))
   {
      const Animation* a = animation();
      const bool sways = (a != nullptr) && !_isRigMode && hasSway(rig(), *a);
      _swayedFrames = sways ? framePoses(rig(), *a) : std::vector<Pose>{};
      _swayedRevision = _renderRevision;
      _swayedAnimation = _animationIndex;
   }
   return _swayedFrames;
}

const Pose& Editor::shownPose()
{
   if (_pendingPose || !hasProject())
   {
      return pose();
   }
   const std::vector<Pose>& swayed = swayedFrames();
   return swayed.empty() ? pose() : swayed[wrapFrame(_frame, static_cast<int>(swayed.size()))];
}

void Editor::dropStaleFrameCache()
{
   if ((_frameCacheRevision != _renderRevision) || (_frameCacheAnimation != _animationIndex))
   {
      _frameCache.clear();
      _frameCacheRevision = _renderRevision;
      _frameCacheAnimation = _animationIndex;
   }
}

RenderedFrame* Editor::cachedFrame(int frame)
{
   dropStaleFrameCache();
   const auto it = _frameCache.find(frame);
   return (it == _frameCache.end()) ? nullptr : it->second.get();
}

void Editor::fillFrameCache()
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   dropStaleFrameCache();
   const auto start = std::chrono::steady_clock::now();
   // Nearest frames first, so onion skins and the filmstrip around the playhead fill first.
   for (int distance = 0; distance <= a->frameCount; ++distance)
   {
      for (int f : {_frame - distance, _frame + distance})
      {
         const int wrapped = wrapFrame(f, a->frameCount);
         if (_frameCache.contains(wrapped))
         {
            continue;
         }
         auto rendered = std::make_unique<RenderedFrame>();
         const std::vector<Pose>& swayed = swayedFrames();
         renderInto(*rendered, swayed.empty() ? samplePose(rig(), *a, wrapped) : swayed[wrapped]);
         _frameCache[wrapped] = std::move(rendered);
         if (millisecondsSince(start) > frameCacheBudgetMs)
         {
            return;
         }
      }
   }
}
