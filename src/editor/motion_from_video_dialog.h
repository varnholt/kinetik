#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include <imgui.h>

#include "core/animation.h"
#include "editor/panel.h"
#include "editor/texture.h"
#include "motion/body_mapping.h"
#include "motion/motion_retarget.h"
#include "motion/motion_tracking.h"

class Editor;
class TrackingJob;

// The Motion from video dialog: pick a video of a person, watch the tracked skeleton and the
// character following it side by side, trim, choose the detail, and apply it as a new animation
// or over frames of the current one.
class MotionFromVideoDialog : public Panel
{
public:
   static constexpr const char* windowName = "Motion from video";

   const char* title() const override
   {
      return windowName;
   }

   MotionFromVideoDialog();
   ~MotionFromVideoDialog();

   // Opens the dialog; with a video, starts tracking it at once.
   void open(const std::filesystem::path& video = {});

   void draw(Editor& editor) override;

private:
   enum class Result
   {
      NewAnimation,
      ReplaceFrames
   };

   // Where a pane shows its picture on screen: corner and scale from picture pixels.
   struct PaneView
   {
      ImVec2 corner;
      float scale = 1;
      Vec2 shownFrom;  // the picture pixel at the corner

      ImVec2 toScreen(Vec2 p) const
      {
         return {corner.x + static_cast<float>(p.x - shownFrom.x) * scale, corner.y + static_cast<float>(p.y - shownFrom.y) * scale};
      }
   };

   // The part of the video the person moves in, with some room around: the video pane zooms to it.
   struct VideoRegion
   {
      Vec2 from;
      Vec2 to;
   };

   static VideoRegion regionOfPerson(const TrackedClip& clip);

   void startTracking(Editor& editor);
   void collectTracking(Editor& editor);
   void close();

   void drawSource(Editor& editor);
   void drawEmptyState();
   void drawClip(Editor& editor, float height);
   void drawVideoPane(ImVec2 size);
   void drawCharacterPane(Editor& editor, ImVec2 size);
   void drawTimeline(float width);
   void drawSettings(Editor& editor);
   void drawResultSettings(Editor& editor);
   void drawMotionSettings();
   void drawBodyParts(Editor& editor);
   void drawButtons(Editor& editor);

   void advancePlayback();
   void bakeIfChanged(Editor& editor);
   void findLoopEnd();
   void assignPickedPart(int bone);
   void apply(Editor& editor);

   int shownVideoFrame() const;
   double shownAnimationFrame() const;
   int animationFrameCount() const;

   std::unique_ptr<TrackingJob> _job;
   bool _openRequested = false;
   bool _isTrackRequested = false;
   char _path[1024] = {};
   std::string _message;

   std::optional<TrackedClip> _clip;
   VideoRegion _videoRegion;
   BodyMapping _mapping;
   std::optional<BodyPart> _pickedPart;

   double _startSeconds = 0;
   double _endSeconds = 0;
   double _shownSeconds = 0;
   bool _isPlaying = false;
   std::chrono::steady_clock::time_point _lastTick;
   enum class Drag
   {
      None,
      Start,
      End,
      Playhead
   } _drag = Drag::None;

   int _facing = 0;  // Facing as a segment index
   int _travel = 0;  // 0: in place, 1: keep travel
   int _framesPerSecond = 12;
   float _detail = 0.4f;
   bool _isLoop = false;
   std::string _loopMessage;
   int _result = 0;  // Result as a segment index
   char _name[128] = "motion";

   bool _isBakeStale = true;
   RetargetPlan _plan;
   Animation _baked;

   Texture _videoTexture;
   int _videoTextureFrame = -1;
   Texture _characterTexture;
   bool _isCharacterStale = true;
   double _characterFrame = -1;
};
