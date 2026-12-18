#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include <imgui.h>

#include "core/animation.h"
#include "core/pose.h"
#include "editor/hitbox_overlay.h"
#include "editor/panel.h"
#include "motion/performance_take.h"

namespace actOutCommand
{
inline constexpr const char* record = "Act it out: record dragged bones";
}

// Acting out: the animation plays (slower if wanted, after a count-in) and every bone the artist
// drags on the stage is recorded as keys. Each pass over the loop is one undo step and can add
// another limb on top of the last. Afterwards a small window offers the detail of the last pass.
class ActOutPanel : public Panel
{
public:
   const char* title() const override
   {
      return "Act it out";
   }

   void draw(Editor& editor) override;

   // Counting in or recording.
   bool isActive() const
   {
      return _stage != Stage::Idle;
   }

   // Recording: drags on the stage become keys.
   bool isRecording() const
   {
      return _stage == Stage::Recording;
   }

   // Starts recording the current animation from its first frame, after a short count-in.
   void start(Editor& editor, bool withCountIn = true);
   // Ends recording; a pass in progress still becomes keys.
   void stop(Editor& editor);

   // A drag on the stage while recording: the pose the artist holds on the frame shown, of which
   // `draggedBones` changed. Shows it at once; it becomes keys when the pass ends.
   void capture(Editor& editor, const Pose& pose, const std::vector<int>& draggedBones);
   // Ends a pass over the animation: its take becomes keys, as one undo step.
   void finishPass(Editor& editor);

   // True right after a recording, until anything else changes: the last pass can be cleaned up
   // again.
   bool canCleanUpLastPass(const Editor& editor) const;
   // Writes the last pass again with other clean-up settings, in the same undo step.
   void cleanUpLastPass(Editor& editor, const TakeCleanup& cleanup);

   // The keys the last pass wrote.
   int lastKeyCount() const
   {
      return _lastKeyCount;
   }

   // The red frame around the stage, the count-in and the path the dragged bone has taken.
   void drawStageOverlay(ImDrawList* draw, const StageMapping& stage) const;

private:
   enum class Stage
   {
      Idle,
      CountIn,
      Recording
   };

   void update(Editor& editor);
   void startRecording(Editor& editor);
   void beginPass(Editor& editor);
   Animation& recordedAnimation(Editor& editor) const;
   void drawWindow(Editor& editor);
   double countInSecondsLeft() const;

   Stage _stage = Stage::Idle;
   std::chrono::steady_clock::time_point _countInEnd;
   float _speed = 0.5f;  // playback speed while recording, for precision
   float _speedBefore = 1.0f;
   int _previousFrame = 0;
   int _recordedAnimation = -1;

   // The pass in progress, and the animation as it was before it.
   PerformanceTake _take;
   std::optional<Animation> _beforePass;
   std::vector<Vec2> _trail;  // rig space

   // The last finished pass, to clean it up again.
   PerformanceTake _lastTake;
   std::optional<Animation> _beforeLastTake;
   int _lastKeyCount = 0;
   uint64_t _revisionAfterLastTake = 0;
   TakeCleanup _cleanup;
};
