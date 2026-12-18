#include "editor/scripted_mouse.h"

#include <algorithm>

namespace
{
// A button goes down one frame after the mouse arrives and comes up one frame later, so the
// editor sees the hover before the press.
constexpr int pressFrame = 1;
constexpr int releaseFrame = 2;
}  // namespace

void ScriptedMouse::add(const MouseStep& step)
{
   _steps.push_back(step);
}

bool ScriptedMouse::isEmpty() const
{
   return _steps.empty();
}

int ScriptedMouse::frameCount() const
{
   return static_cast<int>(_steps.size()) * framesPerStep;
}

MouseFrame ScriptedMouse::frame(int frameIndex) const
{
   MouseFrame result;
   if (_steps.empty())
   {
      return result;
   }
   const int index = std::min(frameIndex / framesPerStep, static_cast<int>(_steps.size()) - 1);
   const int phase = frameIndex - index * framesPerStep;
   const MouseStep& step = _steps[index];
   result.x = step.x;
   result.y = step.y;
   const bool isMove = step.button < 0;
   if (isMove && (index > 0))
   {
      const MouseStep& from = _steps[index - 1];
      const float progress = std::min(1.0f, static_cast<float>(phase + 1) / framesPerStep);
      result.x = from.x + (step.x - from.x) * progress;
      result.y = from.y + (step.y - from.y) * progress;
   }
   if (!isMove && (phase == pressFrame) && step.isPressing)
   {
      result.pressedButton = step.button;
   }
   if (!isMove && (phase == releaseFrame) && step.isReleasing)
   {
      result.releasedButton = step.button;
   }
   return result;
}
