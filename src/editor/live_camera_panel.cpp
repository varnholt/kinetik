#include "editor/live_camera_panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <IconsFontAwesome6.h>

#include "editor/act_out_panel.h"
#include "editor/character_pane.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "motion/camera.h"
#include "motion/motion_tracking.h"
#include "motion/pose_detector.h"

namespace
{
constexpr float pictureWidth = 360.0f;
constexpr float labelWidth = 80.0f;
constexpr float lineWidth = 2.5f;
constexpr float jointRadius = 3.0f;
constexpr float windowMargin = 20.0f;
constexpr float windowTop = 60.0f;
constexpr double usualAspect = 0.75;  // height per width of a picture not taken yet

struct PartChoice
{
   const char* label;
   bool FollowedParts::*isFollowed;
   const char* help;
};

constexpr PartChoice partChoices[] = {
   {"Head", &FollowedParts::head, "The head tilts with yours"},
   {"Body", &FollowedParts::body, "The torso leans with yours; the hips go up and down when your feet are in the picture"},
   {"Arms", &FollowedParts::arms, "Upper arms and forearms, with the hands on IK"},
   {"Legs", &FollowedParts::legs, "Thighs, shins and feet: stand back so the camera sees them"},
};
}  // namespace

void LiveCameraPanel::open()
{
   _isOpenRequested = true;
}

void LiveCameraPanel::setFollowedParts(const FollowedParts& parts)
{
   _parts = parts;
}

void LiveCameraPanel::startCamera()
{
   _lastBody.reset();
   _follower = {};
   if (missingPoseTracking())
   {
      return;
   }
   _tracking.setMirrored(_isMirrored);
   const int camera = _camera;
   _tracking.start([camera] { return openCamera(camera, trackedLongestSide); }, [] { return createPoseDetector(); });
}

void LiveCameraPanel::stopCamera(Editor& editor)
{
   _tracking.stop();
   forgetPerson(editor);
}

void LiveCameraPanel::forgetPerson(Editor& editor)
{
   if (editor.actOutPanel().isActingWithCamera())
   {
      editor.actOutPanel().stop(editor);
   }
   hidePose(editor);
   _lastBody.reset();
   _follower = {};
}

void LiveCameraPanel::follow(Editor& editor, const LiveFrame& frame)
{
   _lastBody = frame.body;
   if ((editor.animation() == nullptr) || editor.isRigMode())
   {
      return;
   }
   _follower.addBody(frame.body, frame.seconds);
   // a recording keeps the plan it started with, so all of a take is measured alike
   if (!editor.actOutPanel().isRecordingFromCamera())
   {
      _follower.plan(editor.rig(), _parts, editor.animation()->facesRight);
   }
   showPose(editor);
}

void LiveCameraPanel::showPose(Editor& editor)
{
   ActOutPanel& actOut = editor.actOutPanel();
   const bool isMouseActing = actOut.isActive() && !actOut.isActingWithCamera();
   // right after a recording the stage shows what was recorded, while Detail and Smoothing are tried
   const bool isReviewing = actOut.canCleanUpLastPass(editor);
   if (!_lastBody || (editor.animation() == nullptr) || editor.isRigMode() || !_follower.canFollow() || isMouseActing || isReviewing)
   {
      hidePose(editor);
      return;
   }
   const Pose base = samplePose(editor.rig(), *editor.animation(), editor.frame());
   const Pose pose = _follower.follow(editor.rig(), *_lastBody, base);
   if (actOut.isRecordingFromCamera())
   {
      _isShowingPose = false;
      actOut.capture(editor, pose, _follower.followedBones(), _follower.followedConstraints());
      return;
   }
   editor.showUnkeyedPose(pose);
   _isShowingPose = true;
}

void LiveCameraPanel::hidePose(Editor& editor)
{
   if (_isShowingPose)
   {
      editor.dropUnkeyedPose();
      _isShowingPose = false;
   }
}

void LiveCameraPanel::draw(Editor& editor)
{
   if (_isOpenRequested)
   {
      _isOpenRequested = false;
      if (!_isOpen)
      {
         _isOpen = true;
         _cameras = listCameras();
         _camera = std::clamp(_camera, 0, std::max(0, static_cast<int>(_cameras.size()) - 1));
         startCamera();
      }
      ImGui::SetWindowFocus(title());
   }
   if (!_isOpen)
   {
      return;
   }
   if (const std::optional<LiveFrame> frame = _tracking.takeLatest())
   {
      _picture.upload(frame->picture);
      follow(editor, *frame);
   }
   else if (!_tracking.isRunning() && _lastBody)
   {
      forgetPerson(editor);  // the camera stopped (unplugged, or taken by another program)
   }
   else if (editor.actOutPanel().isRecordingFromCamera() || !editor.hasUnkeyedChanges())
   {
      // every frame of a recording gets the newest pose; playback drops the shown one each frame
      showPose(editor);
   }

   // over the left-hand lists: the stage stays in view, the act-out window keeps the top right
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(
      {viewport->WorkPos.x + theme::px(windowMargin), viewport->WorkPos.y + theme::px(windowTop)}, ImGuiCond_FirstUseEver
   );
   bool isOpen = true;
   if (ImGui::Begin(title(), &isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse))
   {
      if (const std::optional<std::string> missing = missingPoseTracking())
      {
         ui::emptyState(ICON_FA_CAMERA, "Pose tracking is not available", missing->c_str());
      }
      else
      {
         drawPicture();
         ui::hint(statusText().c_str());
         drawOptions();
         drawButtons(editor);
      }
   }
   ImGui::End();
   if (!isOpen)
   {
      stopCamera(editor);
      _isOpen = false;
   }
}

std::string LiveCameraPanel::statusText() const
{
   if (const std::string error = _tracking.error(); !error.empty())
   {
      return error;
   }
   if (!_tracking.isRunning())
   {
      return "The camera is off.";
   }
   if (_picture.isEmpty())
   {
      return "Starting the camera...";
   }
   if (!_follower.canFollow())
   {
      return "Step into the picture: the character follows the person the camera sees.";
   }
   char text[96];
   std::snprintf(text, sizeof(text), "Following you, %d pictures a second.", static_cast<int>(std::lround(_tracking.trackedPerSecond())));
   return text;
}

void LiveCameraPanel::drawPicture()
{
   const float width = theme::px(pictureWidth);
   const double aspect = _picture.isEmpty() ? usualAspect : static_cast<double>(_picture.height()) / _picture.width();
   const ImVec2 size{width, static_cast<float>(width * aspect)};
   const ImVec2 min = ImGui::GetCursorScreenPos();
   ImGui::Dummy(size);
   drawPaneBackground(min, size);
   if (_picture.isEmpty())
   {
      return;
   }
   PaneView view;
   view.corner = fitIntoPane(min, size, _picture.width(), _picture.height(), view.scale);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddImage(
      _picture.id(), view.corner, view.toScreen({static_cast<double>(_picture.width()), static_cast<double>(_picture.height())})
   );
   if (!_lastBody)
   {
      return;
   }
   const BodyFrame& body = *_lastBody;
   for (const Bone2d& line : stickFigure())
   {
      if (isSeen(body[line.from]) && isSeen(body[line.to]))
      {
         draw->AddLine(
            view.toScreen(body[line.from].position),
            view.toScreen(body[line.to].position),
            theme::color(theme::colors().accentHovered),
            theme::px(lineWidth)
         );
      }
   }
   for (const JointSample& joint : body.joints)
   {
      if (isSeen(joint))
      {
         draw->AddCircleFilled(view.toScreen(joint.position), theme::px(jointRadius), theme::color(theme::colors().text));
      }
   }
}

void LiveCameraPanel::drawOptions()
{
   if (!ui::beginProperties("live camera", theme::px(labelWidth)))
   {
      return;
   }
   if (_cameras.size() > 1)
   {
      ui::property("Camera");
      std::string choices;
      for (const std::string& name : _cameras)
      {
         choices += name + '\0';
      }
      if (ImGui::Combo("##camera", &_camera, choices.c_str()))
      {
         _tracking.stop();
         startCamera();
      }
   }
   ui::property("Mirror", "Like a mirror: raise your right arm and the character raises the arm on the same side of the screen.");
   if (ImGui::Checkbox("##mirror", &_isMirrored))
   {
      _tracking.setMirrored(_isMirrored);
   }
   ui::property("Follow", "The parts of the character that copy you. The others keep playing their keys.");
   for (const PartChoice& choice : partChoices)
   {
      ImGui::Checkbox(choice.label, &(_parts.*choice.isFollowed));
      ui::tooltip(choice.help);
      ImGui::SameLine();
   }
   ImGui::NewLine();
   ui::endProperties();
}

void LiveCameraPanel::drawButtons(Editor& editor)
{
   ActOutPanel& actOut = editor.actOutPanel();
   if (editor.animation() == nullptr)
   {
      ui::hint("Pick an animation: the character copies you on its stage.");
   }
   if (actOut.isActingWithCamera())
   {
      if (ImGui::Button(ICON_FA_STOP "  Stop"))
      {
         actOut.stop(editor);
      }
      ui::tooltip("Stop recording", "Shift+R");
   }
   else
   {
      ImGui::BeginDisabled(!_follower.canFollow() || actOut.isActive() || (editor.animation() == nullptr));
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().record);
      const bool isRecordClicked = ImGui::Button(ICON_FA_CIRCLE "  Record");
      ImGui::PopStyleColor();
      ImGui::EndDisabled();
      ui::tooltip("Count in, then each loop of the animation records your moves as keys", "Shift+R");
      if (isRecordClicked)
      {
         actOut.start(editor, true, ActOutPanel::Performer::Camera);
      }
   }
   ImGui::SameLine();
   if (ImGui::Button("Close"))
   {
      stopCamera(editor);
      _isOpen = false;
   }
}
