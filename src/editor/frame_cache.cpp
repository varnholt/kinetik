#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "core/cycle_tools.h"
#include "core/physics.h"
#include "editor/editor.h"
#include "pixel/frame_renderer.h"

// The rendered frames: the one on screen, and the frames around it that onion skins ask for,
// rendered a few at a time.

namespace
{
constexpr double frameCacheBudgetMs = 10.0;
// A full render slower than this makes way for quick ones while the pose keeps changing.
constexpr double slowRenderMs = 25.0;
// Quick renders are this many times smaller each way (a quarter of the pixels): sharp enough to
// judge a pose, and for the dragon about 7 ms against 23 ms for the full picture.
constexpr int draftReduction = 2;
// Changes closer together than this are one gesture, e.g. a drag or playback.
constexpr std::chrono::milliseconds settleTime{250};

double millisecondsSince(std::chrono::steady_clock::time_point start)
{
   return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

void Editor::invalidateRenders()
{
   _isShownPoseValid = false;
   invalidateCurrentFrame();
}

void Editor::invalidateCurrentFrame()
{
   _isCurrentFrameValid = false;
   _lastChange = std::chrono::steady_clock::now();
}

bool Editor::isChanging() const
{
   return (std::chrono::steady_clock::now() - _lastChange) < settleTime;
}

RenderedFrame& Editor::currentFrame()
{
   if (!hasProject())
   {
      return *_currentFrame;
   }
   const bool isDraftWanted = isChanging() && (_fullRenderMilliseconds > slowRenderMs);
   if (!_isCurrentFrameValid && isDraftWanted)
   {
      // The sprite keeps its last full render until the changes stop.
      _currentFrame->large = renderLargeReduced(*_project, shownPose(), cell(), shownSkin(), draftReduction);
      _currentFrame->largeTexture.upload(_currentFrame->large);
      _isCurrentFrameValid = true;
      _isCurrentFrameDraft = true;
   }
   else if (!_isCurrentFrameValid || (_isCurrentFrameDraft && !isDraftWanted))
   {
      const auto start = std::chrono::steady_clock::now();
      renderInto(*_currentFrame, shownPose());
      _fullRenderMilliseconds = millisecondsSince(start);
      _isCurrentFrameValid = true;
      _isCurrentFrameDraft = false;
   }
   return *_currentFrame;
}

ImVec2 Editor::largeArtSize()
{
   const CellLayout shown = cell();
   const int scale = _project->settings.pixel.scale;
   return {static_cast<float>(shown.width * scale), static_cast<float>(shown.height * scale)};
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
   if (it == _frameCache.end())
   {
      _wantedFrames.insert(frame);
      return nullptr;
   }
   return it->second.get();
}

void Editor::fillFrameCache()
{
   Animation* a = animation();
   if ((a == nullptr) || isChanging())
   {
      return;
   }
   dropStaleFrameCache();
   const auto start = std::chrono::steady_clock::now();
   // Nearest frames first, so the onion skins next to the playhead show first.
   std::vector<int> wanted(_wantedFrames.begin(), _wantedFrames.end());
   _wantedFrames.clear();
   std::ranges::sort(wanted, {}, [this, a](int f) { return std::min(std::abs(f - _frame), a->frameCount - std::abs(f - _frame)); });
   for (int f : wanted)
   {
      if ((f < 0) || (f >= a->frameCount) || _frameCache.contains(f))
      {
         continue;
      }
      auto rendered = std::make_unique<RenderedFrame>();
      const std::vector<Pose>& swayed = swayedFrames();
      renderInto(*rendered, swayed.empty() ? samplePose(rig(), *a, f) : swayed[f]);
      _frameCache[f] = std::move(rendered);
      if (millisecondsSince(start) > frameCacheBudgetMs)
      {
         return;
      }
   }
}
