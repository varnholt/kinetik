#pragma once

#include <vector>

// One step of scripted mouse input: go to a point, optionally with a button going down or up.
struct MouseStep
{
   float x = 0;
   float y = 0;
   int button = -1;          // -1: only move there
   bool isPressing = true;   // the button goes down here (false: it is down from a press step)
   bool isReleasing = true;  // the button comes up here (false: it stays down for a drag)
};

// What the mouse does on one frame of a script.
struct MouseFrame
{
   float x = 0;
   float y = 0;
   int pressedButton = -1;   // goes down on this frame
   int releasedButton = -1;  // comes up on this frame
};

// Mouse input played from a script, for pictures and recordings of the editor without a person at
// the screen: one step every few frames. A move glides from the point before over its frames, so
// drags and the cursor look continuous in a recording; a button step jumps to its point, so the
// click lands exactly there.
class ScriptedMouse
{
public:
   static constexpr int framesPerStep = 6;

   void add(const MouseStep& step);
   bool isEmpty() const;

   // Frames until the last step is done.
   int frameCount() const;

   // The mouse on this frame, counted from the first step. After the last step it rests there.
   MouseFrame frame(int frameIndex) const;

private:
   std::vector<MouseStep> _steps;
};
