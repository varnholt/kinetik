#pragma once

#include "editor/panel.h"

class Editor;
struct Pose;

// The New animation dialog: name, length and frame rate of a new looping animation, and the pose
// it starts from. The start pose is keyed on frame 0 and on the loop end.
class NewCycleDialog : public Panel
{
public:
   static constexpr const char* windowName = "New animation";

   const char* title() const override
   {
      return windowName;
   }

   bool needsProject() const override
   {
      return false;
   }

   void open()
   {
      _openRequested = true;
   }

   void draw(Editor& editor) override;

private:
   static constexpr int defaultFrameCount = 8;
   static constexpr int defaultFramesPerSecond = 12;

   void suggestName(Editor& editor);
   void drawFields(Editor& editor);
   Pose startPose(Editor& editor) const;
   void createCycle(Editor& editor);

   bool _openRequested = false;
   char _name[128] = "";
   int _frameCount = defaultFrameCount;
   int _framesPerSecond = defaultFramesPerSecond;
   int _startOption = 0;  // 0: setup pose, 1: the pose on the stage, 2 and up: the saved poses
   bool _isTwoStepCycle = false;
};
