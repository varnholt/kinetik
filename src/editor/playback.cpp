#include "core/cycle_tools.h"
#include "editor/editor.h"

// Playing the animation and moving between its frames.

namespace
{
// Hold the last pose of a once-only animation this long before the editor plays it again.
constexpr double repeatPauseMilliseconds = 500.0;
}  // namespace

void Editor::setFrame(int frame)
{
   const Animation* a = animation();
   const int last = (a != nullptr) ? a->frameCount : 0;
   frame = std::clamp(frame, 0, last);
   if (frame == _frame)
   {
      return;
   }
   if (_pendingPose)
   {
      _pendingPose.reset();
      showStatus("Unkeyed changes were dropped (press K to key them, or turn on auto key)");
   }
   _frame = frame;
   invalidateRenders();
   stopSounds();
   playEventSounds(_frame);
}

void Editor::stepFrame(int delta)
{
   const Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   const int count = std::max(1, a->frameCount);
   setFrame(wrapFrame(_frame + delta, count));
}

void Editor::togglePlay()
{
   if (animation() == nullptr)
   {
      return;
   }
   _isPlaying = !_isPlaying;
   _playAccumulatorMs = 0;
   const auto order = animation()->playbackFrames();
   const auto it = std::ranges::find(order, _frame);
   _playIndex = (it == order.end()) ? 0 : static_cast<size_t>(it - order.begin());
   stopSounds();
   if (_isPlaying)
   {
      playEventSounds(_frame);
   }
}

void Editor::advancePlayback()
{
   Animation* a = animation();
   if (!_isPlaying || (a == nullptr))
   {
      return;
   }
   _playAccumulatorMs += ImGui::GetIO().DeltaTime * millisecondsPerSecond * view.playbackSpeed;
   const double frameMs = std::max(1.0, a->frameMilliseconds);
   const auto order = a->playbackFrames();
   bool moved = false;
   while (_playAccumulatorMs >= frameMs)
   {
      _playAccumulatorMs -= frameMs;
      ++_playIndex;
      if (_playIndex >= order.size())
      {
         if (a->loopMode == LoopMode::Once)
         {
            _playIndex = order.size() - 1;
            if (!view.repeatPlayback)
            {
               _isPlaying = false;
               break;
            }
            // Hold the last pose for a moment so the end reads, then start over.
            if (_endPauseMs <= 0)
            {
               _endPauseMs = repeatPauseMilliseconds;
            }
            _endPauseMs -= frameMs;
            if (_endPauseMs > 0)
            {
               continue;
            }
         }
         _playIndex = 0;
         _endPauseMs = 0;
      }
      moved = true;
      playEventSounds(order[_playIndex]);  // also on frames a slow screen skips
   }
   if (moved)
   {
      _pendingPose.reset();
      _frame = order[_playIndex];
      invalidateRenders();
   }
}
