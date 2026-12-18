#pragma once

#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include "editor/panel.h"
#include "editor/texture.h"
#include "motion/live_follow.h"
#include "motion/live_tracking.h"

// The live camera: the character on the stage copies the person in front of the webcam, and
// Record acts it out (count-in, a take per loop, Detail and Smoothing afterwards) like dragging
// bones with the mouse. Motion from video does the same for a filmed clip.
class LiveCameraPanel : public Panel
{
public:
   const char* title() const override
   {
      return "Live camera";
   }

   // Opens the window and starts the camera.
   void open();

   void draw(Editor& editor) override;

   // A tracked picture: the character takes the pose on the stage, or while recording, keys it.
   void follow(Editor& editor, const LiveFrame& frame);

   // The parts of the character that copy the person.
   void setFollowedParts(const FollowedParts& parts);

   // The character copies a person: recording takes them, not the mouse.
   bool isFollowing() const
   {
      return _follower.canFollow();
   }

private:
   void startCamera();
   void stopCamera(Editor& editor);
   // Ends following (and recording) the person, e.g. when the camera stops.
   void forgetPerson(Editor& editor);
   // Puts the character into the pose of the last tracked body over the frame shown.
   void showPose(Editor& editor);
   void hidePose(Editor& editor);

   void drawPicture();
   void drawOptions();
   void drawButtons(Editor& editor);
   std::string statusText() const;

   bool _isOpen = false;
   bool _isOpenRequested = false;
   std::vector<std::string> _cameras;
   int _camera = 0;
   bool _isMirrored = true;
   FollowedParts _parts;

   LiveTracking _tracking;
   LiveFollower _follower;
   std::optional<BodyFrame> _lastBody;
   bool _isShowingPose = false;  // the stage shows the followed pose as unkeyed changes
   Texture _picture{Texture::Filter::Smooth};
};
