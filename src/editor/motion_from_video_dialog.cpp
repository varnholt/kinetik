#include "editor/motion_from_video_dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include <IconsFontAwesome6.h>

#include "editor/character_pane.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "io/utf8_path.h"
#include "motion/body_measures.h"
#include "motion/motion_bake.h"
#include "motion/pose_detector.h"
#include "motion/tracking_job.h"
#include "pixel/frame_renderer.h"

namespace
{
constexpr float dialogWidth = 1180.0f;
constexpr float dialogHeight = 760.0f;
constexpr float viewportShare = 0.92f;
constexpr float settingsWidth = 380.0f;
constexpr float labelWidth = 104.0f;
constexpr float buttonWidth = 110.0f;
constexpr float timelineHeight = 30.0f;
constexpr float handleWidth = 6.0f;
constexpr float pickDistance = 10.0f;
constexpr float jointRadius = 3.5f;
constexpr float lineWidth = 2.5f;
constexpr float pickedLineWidth = 4.0f;
constexpr float paneRounding = 4.0f;  // the timeline bar
constexpr int maxFrameRate = 60;
constexpr float percent = 100.0f;
constexpr double regionMargin = 0.25;  // room around the person in the zoomed video, per side

const std::array<ui::Segment, 3> facingSegments{{
   {"Auto", "Turn the person to the way the character is drawn"},
   {"As filmed", "Keep the direction of the video"},
   {"Mirrored", "Flip the video left to right"},
}};

const std::array<ui::Segment, 2> travelSegments{{
   {"In place", "The character moves on the spot, as cycles for games want it"},
   {"Keep travel", "The character moves across the picture as the person did"},
}};

const std::array<ui::Segment, 2> resultSegments{{
   {"New animation", "Add the motion as a new animation"},
   {"Replace frames", "Put the motion into the current animation, from the frame on the stage on"},
}};

Facing facingOf(int segment)
{
   constexpr std::array<Facing, 3> facings{Facing::Auto, Facing::AsFilmed, Facing::Mirrored};
   return facings[static_cast<size_t>(segment)];
}

std::string secondsText(double seconds)
{
   char text[32];
   std::snprintf(text, sizeof(text), "%.2f s", seconds);
   return text;
}

}  // namespace

MotionFromVideoDialog::MotionFromVideoDialog() : _job(std::make_unique<TrackingJob>()), _characterTexture(Texture::Filter::Smooth)
{
}

MotionFromVideoDialog::~MotionFromVideoDialog() = default;

void MotionFromVideoDialog::open(const std::filesystem::path& video)
{
   _openRequested = true;
   if (!video.empty())
   {
      const std::string text = video.string();
      std::snprintf(_path, sizeof(_path), "%s", text.c_str());
      _isTrackRequested = true;
   }
}

void MotionFromVideoDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   const ImVec2 size{
      std::min(theme::px(dialogWidth), viewport->WorkSize.x * viewportShare),
      std::min(theme::px(dialogHeight), viewport->WorkSize.y * viewportShare),
   };
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   ImGui::SetNextWindowSize(size, ImGuiCond_Appearing);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(16), theme::px(14)});
   const bool isOpen = ImGui::BeginPopupModal(windowName, nullptr, ImGuiWindowFlags_NoSavedSettings);
   ImGui::PopStyleVar();
   if (!isOpen)
   {
      return;
   }
   if (_isTrackRequested)
   {
      _isTrackRequested = false;
      startTracking(editor);
   }
   collectTracking(editor);
   drawSource(editor);
   ImGui::Spacing();
   const float buttonsHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
   const float bodyHeight = ImGui::GetContentRegionAvail().y - buttonsHeight;
   if (_clip)
   {
      drawClip(editor, bodyHeight);
   }
   else
   {
      ImGui::BeginChild("empty", {0, bodyHeight});
      drawEmptyState();
      ImGui::EndChild();
   }
   drawButtons(editor);
   ImGui::EndPopup();
}

// --- tracking -------------------------------------------------------------------------------

void MotionFromVideoDialog::startTracking(Editor& editor)
{
   if (const auto missing = missingPoseTracking())
   {
      _message = *missing;
      return;
   }
   _clip.reset();
   _message.clear();
   _isPlaying = false;
   // fingers take two more looks per frame: only worth it for a character with hands to move
   const bool hasHands = autoMapBody(editor.rig(), NearSide::Left).mapsHands();
   const std::filesystem::path video = utf8Path(_path);
   _job->start(video, hasHands ? FingerTracking::On : FingerTracking::Off);
   const std::u8string stem = video.stem().u8string();
   std::snprintf(_name, sizeof(_name), "%.*s", static_cast<int>(stem.size()), reinterpret_cast<const char*>(stem.data()));
   _framesPerSecond = (editor.animation() != nullptr)
                         ? static_cast<int>(std::lround(framesPerSecond(editor.animation()->frameMilliseconds)))
                         : _framesPerSecond;
}

void MotionFromVideoDialog::collectTracking(Editor& editor)
{
   auto result = _job->takeResult();
   if (!result)
   {
      return;
   }
   if (!*result)
   {
      _message = result->error();
      return;
   }
   _clip = std::move(**result);
   _videoRegion = regionOfPerson(*_clip);
   _mapping = autoMapBody(editor.rig(), nearSideOf(measureBody(_clip->track)));
   _pickedPart.reset();
   _startSeconds = 0;
   _endSeconds = _clip->track.lastSeconds();
   _shownSeconds = 0;
   _videoTextureFrame = -1;
   _isBakeStale = true;
   _loopMessage.clear();
   _message = "Tracked " + std::to_string(_clip->track.frames.size()) +
              (hasFingers(_clip->track) ? " frames, with fingers. " : " frames. ") + std::to_string(_mapping.mappedCount()) + " of " +
              std::to_string(bodyPartCount) + " body parts found a bone.";
   if (hasCameraMoved(_clip->track))
   {
      _message += " The camera follows the person: Travel measures the way against the background.";
   }
}

void MotionFromVideoDialog::close()
{
   _job->cancel();
   _isPlaying = false;
   ImGui::CloseCurrentPopup();
}

// --- layout ---------------------------------------------------------------------------------

void MotionFromVideoDialog::drawSource(Editor& editor)
{
   const bool isTracking = _job->isRunning();
   ImGui::BeginDisabled(isTracking);
   if (hasNativeFileDialog())
   {
      if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Choose a video..."))
      {
         askForFileToOpen(
            FileChoice::Video,
            [this, &editor](const std::filesystem::path& file)
            {
               const std::string text = file.string();
               std::snprintf(_path, sizeof(_path), "%s", text.c_str());
               startTracking(editor);
            }
         );
      }
      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("%s", (_path[0] == 0) ? "No video yet" : _path);
   }
   else
   {
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - theme::px(buttonWidth) - ImGui::GetStyle().ItemSpacing.x);
      ImGui::InputTextWithHint("##video", "Path of a video file (mp4, mov, webm, ...)", _path, sizeof(_path));
      ImGui::SameLine();
      if (ImGui::Button("Track", {theme::px(buttonWidth), 0}) && (_path[0] != 0))
      {
         startTracking(editor);
      }
   }
   ImGui::EndDisabled();

   if (isTracking)
   {
      const float progress = _job->progress();
      char overlay[64];
      std::snprintf(overlay, sizeof(overlay), "Tracking the person... %d %%", static_cast<int>(progress * percent));
      ImGui::ProgressBar(
         progress, {ImGui::GetContentRegionAvail().x - theme::px(buttonWidth) - ImGui::GetStyle().ItemSpacing.x, 0}, overlay
      );
      ImGui::SameLine();
      if (ImGui::Button(ICON_FA_STOP "  Stop", {theme::px(buttonWidth), 0}))
      {
         _job->cancel();  // the job then hands back "Tracking stopped"
      }
      ui::tooltip("Stop tracking; the dialog stays open to choose another video");
   }
   else if (!_message.empty())
   {
      ui::hint(_message.c_str());
   }
}

void MotionFromVideoDialog::drawEmptyState()
{
   const std::optional<std::string> missing = missingPoseTracking();
   if (missing)
   {
      ui::emptyState(ICON_FA_PERSON_WALKING, "Pose tracking is not available", missing->c_str());
      return;
   }
   ui::emptyState(
      ICON_FA_PERSON_WALKING,
      "Act it out, Kinetik keys it",
      "Film the move with a phone or webcam: one person, whole body in the picture, from the side for walks and runs. Kinetik "
      "finds the joints on your PC, nothing is uploaded."
   );
}

void MotionFromVideoDialog::drawClip(Editor& editor, float height)
{
   advancePlayback();
   bakeIfChanged(editor);
   const float settings = theme::px(settingsWidth);
   const float viewsWidth = ImGui::GetContentRegionAvail().x - settings - ImGui::GetStyle().ItemSpacing.x;
   ImGui::BeginChild("views", {viewsWidth, height});
   const float timeline = theme::px(timelineHeight) + ImGui::GetTextLineHeightWithSpacing() * 2 + ImGui::GetFrameHeightWithSpacing();
   const float paneHeight = std::max(ImGui::GetContentRegionAvail().y - timeline, theme::px(120));
   const float paneWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
   drawVideoPane({paneWidth, paneHeight});
   ImGui::SameLine();
   drawCharacterPane(editor, {paneWidth, paneHeight});
   drawTimeline(ImGui::GetContentRegionAvail().x);
   ImGui::EndChild();
   ImGui::SameLine();
   ImGui::BeginChild("settings", {0, height});
   drawSettings(editor);
   ImGui::EndChild();
}

// --- the two pictures -----------------------------------------------------------------------

void MotionFromVideoDialog::drawVideoPane(ImVec2 size)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("video", size);
   const bool isClicked = ImGui::IsItemClicked();
   drawPaneBackground(min, size);
   const int frame = shownVideoFrame();
   if (frame != _videoTextureFrame)
   {
      _videoTexture.upload(_clip->frames[static_cast<size_t>(frame)]);
      _videoTextureFrame = frame;
   }
   const Vec2 regionSize = _videoRegion.to - _videoRegion.from;
   PaneView view;
   view.corner = fitIntoPane(min, size, static_cast<int>(regionSize.x), static_cast<int>(regionSize.y), view.scale);
   view.shownFrom = _videoRegion.from;
   const ImVec2 uvFrom{
      static_cast<float>(_videoRegion.from.x / _videoTexture.width()), static_cast<float>(_videoRegion.from.y / _videoTexture.height())
   };
   const ImVec2 uvTo{
      static_cast<float>(_videoRegion.to.x / _videoTexture.width()), static_cast<float>(_videoRegion.to.y / _videoTexture.height())
   };
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->PushClipRect(min, {min.x + size.x, min.y + size.y}, true);
   draw->AddImage(_videoTexture.id(), view.toScreen(_videoRegion.from), view.toScreen(_videoRegion.to), uvFrom, uvTo);

   const BodyFrame& body = _clip->track.frames[static_cast<size_t>(frame)];
   const ImVec2 mouse = ImGui::GetIO().MousePos;
   std::optional<BodyPart> hovered;
   float hoveredDistance = theme::px(pickDistance);
   for (int i = 0; i < bodyPartCount; ++i)
   {
      const BodyPart part = static_cast<BodyPart>(i);
      const BodyPartInfo& info = bodyPartInfo(part);
      if (isHandPart(part) && (!isJointSeen(body, info.from) || !isJointSeen(body, info.to)))
      {
         continue;  // fingers that were not tracked have no place to show
      }
      const ImVec2 a = view.toScreen(jointPosition(body, info.from));
      const ImVec2 b = view.toScreen(jointPosition(body, (part == BodyPart::Hips) ? info.from : info.to));
      const bool isPicked = _pickedPart == part;
      const ImVec4 colour =
         isPicked ? theme::colors().key : ((_mapping[part] != unmapped) ? theme::colors().accentHovered : theme::colors().textDim);
      draw->AddLine(a, b, theme::color(colour), theme::px(isPicked ? pickedLineWidth : lineWidth));
      const float distance = distanceToSegment(mouse, a, b);
      if (ImGui::IsItemHovered() && (distance < hoveredDistance))
      {
         hovered = part;
         hoveredDistance = distance;
      }
   }
   for (int j = 0; j < jointCount; ++j)
   {
      const JointSample& joint = body.joints[j];
      if ((j >= bodyJointCount) && !isSeen(joint))
      {
         continue;  // fingers that were not tracked
      }
      const ImVec4 colour = isSeen(joint) ? theme::colors().text : theme::colors().danger;
      draw->AddCircleFilled(view.toScreen(joint.position), theme::px(jointRadius), theme::color(colour));
   }
   draw->PopClipRect();
   if (hovered)
   {
      ImGui::SetTooltip("%s: click, then click its bone on the character", bodyPartInfo(*hovered).label);
   }
   if (isClicked)
   {
      _pickedPart = hovered;
   }
}

void MotionFromVideoDialog::drawCharacterPane(Editor& editor, ImVec2 size)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("character", size);
   const bool isClicked = ImGui::IsItemClicked();
   drawPaneBackground(min, size);
   const Rig& rig = editor.rig();
   const double frame = shownAnimationFrame();
   const Pose pose = samplePose(rig, _baked, frame);
   const CellLayout cell = editor.cell();
   if (_isCharacterStale || (frame != _characterFrame))
   {
      _characterTexture.upload(renderLarge(editor.project(), pose, cell, editor.shownSkin()));
      _characterFrame = frame;
      _isCharacterStale = false;
   }
   PaneView view;
   view.corner = fitIntoPane(min, size, _characterTexture.width(), _characterTexture.height(), view.scale);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddImage(
      _characterTexture.id(),
      view.corner,
      {view.corner.x + _characterTexture.width() * view.scale, view.corner.y + _characterTexture.height() * view.scale}
   );

   // Bones on top of the character, the mapped ones bright: click one to give it the picked body part.
   const WorldPose world = solveWorld(rig, pose);
   const Affine canvas = editor.project().canvasView(cell);
   const ImVec2 mouse = ImGui::GetIO().MousePos;
   int hovered = unmapped;
   float hoveredDistance = theme::px(pickDistance);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      if (rig.isIkTarget(bone) || (rig.bones[i].length <= 0))
      {
         continue;
      }
      const ImVec2 a = view.toScreen(canvas.apply(world.origin(bone)));
      const ImVec2 b = view.toScreen(canvas.apply(world.tip(bone, rig.bones[i].length)));
      const bool isMapped = std::ranges::find(_mapping.bones, bone) != _mapping.bones.end();
      const bool isPicked = _pickedPart && (_mapping[*_pickedPart] == bone);
      const ImVec4 colour = isPicked ? theme::colors().key : (isMapped ? theme::colors().accentHovered : theme::colors().textFaint);
      draw->AddLine(a, b, theme::color(colour), theme::px(isPicked ? pickedLineWidth : lineWidth));
      const float distance = distanceToSegment(mouse, a, b);
      if (ImGui::IsItemHovered() && (distance < hoveredDistance))
      {
         hovered = bone;
         hoveredDistance = distance;
      }
   }
   if (hovered != unmapped)
   {
      ImGui::SetTooltip(
         _pickedPart ? "%s: click to let it follow the picked body part" : "%s: pick a body part on the video first",
         rig.bones[static_cast<size_t>(hovered)].name.c_str()
      );
   }
   if (isClicked && (hovered != unmapped))
   {
      assignPickedPart(hovered);
   }
}

void MotionFromVideoDialog::drawTimeline(float width)
{
   if (ui::iconButton(_isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY, _isPlaying ? "Pause" : "Play the trimmed part"))
   {
      _isPlaying = !_isPlaying;
   }
   ImGui::SameLine();
   const double total = std::max(_clip->track.lastSeconds(), 1e-6);
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float barWidth = std::max(width - (min.x - ImGui::GetWindowPos().x), theme::px(100));
   const ImVec2 size{barWidth, theme::px(timelineHeight)};
   ImGui::InvisibleButton("timeline", size);
   auto xOf = [&](double seconds) { return min.x + static_cast<float>(seconds / total) * size.x; };
   const float mouseSeconds = static_cast<float>(std::clamp((ImGui::GetIO().MousePos.x - min.x) / size.x, 0.0f, 1.0f) * total);
   if (ImGui::IsItemActivated())
   {
      const float mouse = ImGui::GetIO().MousePos.x;
      const float grab = theme::px(handleWidth * 2);
      _drag = (std::abs(mouse - xOf(_startSeconds)) < grab) ? Drag::Start
              : (std::abs(mouse - xOf(_endSeconds)) < grab) ? Drag::End
                                                            : Drag::Playhead;
      _isPlaying = false;
   }
   if (ImGui::IsItemActive())
   {
      if (_drag == Drag::Start)
      {
         _startSeconds = std::min<double>(mouseSeconds, _endSeconds - 1.0 / _clip->track.framesPerSecond);
         _shownSeconds = _startSeconds;
         _isBakeStale = true;
      }
      else if (_drag == Drag::End)
      {
         _endSeconds = std::max<double>(mouseSeconds, _startSeconds + 1.0 / _clip->track.framesPerSecond);
         _shownSeconds = _endSeconds;
         _isBakeStale = true;
      }
      else
      {
         _shownSeconds = mouseSeconds;
      }
   }
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float rounding = theme::px(paneRounding);
   draw->AddRectFilled(min, {min.x + size.x, min.y + size.y}, theme::color(theme::colors().fieldBackground), rounding);
   draw->AddRectFilled({xOf(_startSeconds), min.y}, {xOf(_endSeconds), min.y + size.y}, theme::color(theme::colors().accentSoft));
   for (const double edge : {_startSeconds, _endSeconds})
   {
      const float x = xOf(edge);
      draw->AddRectFilled(
         {x - theme::px(handleWidth) * 0.5f, min.y},
         {x + theme::px(handleWidth) * 0.5f, min.y + size.y},
         theme::color(theme::colors().accent),
         rounding
      );
   }
   const float playhead = xOf(_shownSeconds);
   draw->AddLine(
      {playhead, min.y - theme::px(2)}, {playhead, min.y + size.y + theme::px(2)}, theme::color(theme::colors().key), theme::px(2)
   );
   if (ImGui::IsItemHovered())
   {
      ImGui::SetTooltip("Drag the blue edges to trim, anywhere else to look through the video");
   }

   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::Text(
      "%s of %s   |   used: %s to %s (%s), %d frames",
      secondsText(_shownSeconds).c_str(),
      secondsText(total).c_str(),
      secondsText(_startSeconds).c_str(),
      secondsText(_endSeconds).c_str(),
      secondsText(_endSeconds - _startSeconds).c_str(),
      animationFrameCount()
   );
   ImGui::PopStyleColor();
}

// --- settings -------------------------------------------------------------------------------

void MotionFromVideoDialog::drawSettings(Editor& editor)
{
   drawResultSettings(editor);
   drawMotionSettings();
   drawBodyParts(editor);
}

void MotionFromVideoDialog::drawResultSettings(Editor& editor)
{
   if (!ui::section("Result"))
   {
      return;
   }
   if (editor.animation() == nullptr)
   {
      _result = static_cast<int>(Result::NewAnimation);
   }
   ImGui::BeginDisabled(editor.animation() == nullptr);
   ui::segmented("result", &_result, resultSegments);
   ImGui::EndDisabled();
   if (_result == static_cast<int>(Result::NewAnimation))
   {
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##name", "Name of the new animation", _name, sizeof(_name));
   }
   else
   {
      const std::string text = "Frames " + std::to_string(editor.frame()) + " to " +
                               std::to_string(editor.frame() + _baked.lastKeyFrame()) + " of " + editor.animation()->name +
                               " get the motion; other bones keep their keys.";
      ui::hint(text.c_str());
   }
}

void MotionFromVideoDialog::drawMotionSettings()
{
   if (!ui::section("Motion") || !ui::beginProperties("motion", labelWidth))
   {
      return;
   }
   ui::property("Facing", "Side views: which way the character looks. Front limbs follow the side nearer to the camera.");
   _isBakeStale |= ui::segmented("facing", &_facing, facingSegments);
   ui::property("Travel", "Walks and runs move across the picture; games usually want them in place.");
   _isBakeStale |= ui::segmented("travel", &_travel, travelSegments);
   ui::property("Frame rate");
   if (ImGui::InputInt("##fps", &_framesPerSecond))
   {
      _framesPerSecond = std::clamp(_framesPerSecond, 1, maxFrameRate);
      _isBakeStale = true;
   }
   ui::property("Detail", "Left: only the big moves, few keys to clean up. Right: every nuance of the video, many keys.");
   float detail = _detail * percent;
   if (ImGui::SliderFloat("##detail", &detail, 0, percent, "%.0f %%"))
   {
      _detail = detail / percent;
      _isBakeStale = true;
   }
   ui::property("");
   ImGui::TextDisabled("%d keys on %d frames", keyCount(_baked), animationFrameCount());
   ui::property("Loop", "The last frame returns to the first, so the animation plays round and round.");
   _isBakeStale |= ImGui::Checkbox("##loop", &_isLoop);
   ImGui::SameLine();
   if (ImGui::Button("Find the cycle"))
   {
      findLoopEnd();
   }
   ui::tooltip("Trims the end to where the pose of the start comes back: one step of a walk, one beat of a dance.");
   if (!_loopMessage.empty())
   {
      ui::property("");
      ui::hint(_loopMessage.c_str());
   }
   ui::endProperties();
}

void MotionFromVideoDialog::drawBodyParts(Editor& editor)
{
   const std::string choices = boneChoices(editor.rig(), "(none)");
   if (ui::section("Body parts"))
   {
      ui::hint("Click a body part on the video, then the bone that should follow it. Or pick the bone here.");
      drawPartRows("parts", choices, 0, static_cast<int>(BodyPart::LeftHand));
   }
   if (ui::section("Hands and fingers", _mapping.mapsHands()))
   {
      ui::hint(
         hasFingers(_clip->track) ? "Hand and finger bones follow the tracked fingers."
                                  : "The fingers were not tracked: Kinetik tracks them when the character has a bone named "
                                    "hand, thumb, index, middle, ring or little (pinky). Track again after naming them."
      );
      drawPartRows("hands", choices, static_cast<int>(BodyPart::LeftHand), bodyPartCount);
   }
}

void MotionFromVideoDialog::drawPartRows(const char* id, const std::string& choices, int first, int end)
{
   if (!ui::beginProperties(id, labelWidth))
   {
      return;
   }
   for (int i = first; i < end; ++i)
   {
      const BodyPart part = static_cast<BodyPart>(i);
      ui::property(bodyPartInfo(part).label);
      if (ImGui::IsItemClicked())
      {
         _pickedPart = part;
      }
      ImGui::PushID(i);
      int choice = _mapping[part] + 1;
      const bool isPicked = _pickedPart == part;
      if (isPicked)
      {
         ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::colors().accentSoft);
      }
      if (ImGui::Combo("##bone", &choice, choices.c_str()))
      {
         _mapping[part] = choice - 1;
         _isBakeStale = true;
      }
      if (isPicked)
      {
         ImGui::PopStyleColor();
      }
      ImGui::PopID();
   }
   ui::endProperties();
}

void MotionFromVideoDialog::drawButtons(Editor& editor)
{
   ImGui::Separator();
   ImGui::Spacing();
   const float width = theme::px(buttonWidth);
   // Without a tracked clip there is nothing to apply: the button stays away instead of looking
   // dim, and Cancel moves to the right edge in its place.
   const bool canApply = _clip && (_mapping.mappedCount() > 0);
   const float buttonsWidth = canApply ? (width * 2 + ImGui::GetStyle().ItemSpacing.x) : width;
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonsWidth);
   if (ImGui::Button("Cancel", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      close();
      return;
   }
   if (!canApply)
   {
      return;
   }
   ImGui::SameLine();
   if (ui::primaryButton("Apply", {width, 0}))
   {
      apply(editor);
      close();
   }
}

// --- behaviour ------------------------------------------------------------------------------

void MotionFromVideoDialog::advancePlayback()
{
   if (!_isPlaying)
   {
      return;
   }
   _shownSeconds += ImGui::GetIO().DeltaTime;
   if ((_shownSeconds > _endSeconds) || (_shownSeconds < _startSeconds))
   {
      _shownSeconds = _startSeconds;
   }
}

void MotionFromVideoDialog::bakeIfChanged(Editor& editor)
{
   if (!_isBakeStale)
   {
      return;
   }
   RetargetSettings settings;
   settings.facing = facingOf(_facing);
   settings.keepsTravel = _travel == 1;
   settings.rigFacesRight = (editor.animation() != nullptr) ? editor.animation()->facesRight : true;
   settings.startSeconds = _startSeconds;
   settings.endSeconds = _endSeconds;
   _plan = planRetarget(editor.rig(), _mapping, _clip->track, settings);
   BakeSettings bake;
   bake.name = _name;
   bake.framesPerSecond = _framesPerSecond;
   bake.detail = _detail;
   bake.isLoop = _isLoop;
   _baked = bakeMotion(editor.rig(), _plan, _clip->track, bake);
   _isBakeStale = false;
   _isCharacterStale = true;
}

void MotionFromVideoDialog::findLoopEnd()
{
   const LoopMatch match = findLoop(_clip->track, _startSeconds, _clip->track.lastSeconds());
   const bool isLaterStart = match.startSeconds > _startSeconds;
   _startSeconds = match.startSeconds;
   _endSeconds = match.endSeconds;
   _shownSeconds = _startSeconds;
   _isLoop = true;
   _isBakeStale = true;
   if (!match.hasMove)
   {
      _loopMessage = "No cycle: the person hardly moves after " + secondsText(_startSeconds) + ". Try another start.";
   }
   else if (isCleanLoop(match))
   {
      _loopMessage = "Found a cycle of " + secondsText(match.endSeconds - _startSeconds) +
                     (isLaterStart ? ", from " + secondsText(_startSeconds) + " where the person sets off." : ".");
   }
   else
   {
      _loopMessage = "No clean cycle: the closest return is at " + secondsText(match.endSeconds) + ". Try another start, or a longer clip.";
   }
}

void MotionFromVideoDialog::assignPickedPart(int bone)
{
   if (!_pickedPart)
   {
      const auto it = std::ranges::find(_mapping.bones, bone);
      if (it != _mapping.bones.end())
      {
         _pickedPart = static_cast<BodyPart>(it - _mapping.bones.begin());
      }
      return;
   }
   _mapping[*_pickedPart] = bone;
   _pickedPart.reset();
   _isBakeStale = true;
}

void MotionFromVideoDialog::apply(Editor& editor)
{
   bakeIfChanged(editor);
   Animation motion = _baked;
   motion.name = (_name[0] == 0) ? std::string("motion") : std::string(_name);
   if (_result == static_cast<int>(Result::ReplaceFrames) && (editor.animation() != nullptr))
   {
      const int at = editor.frame();
      editor.edit("motion from video", [&] { placeMotion(*editor.animation(), motion, at); });
      editor.showStatus("Motion placed from frame " + std::to_string(at) + ": " + std::to_string(keyCount(motion)) + " keys");
      return;
   }
   if (editor.animation() != nullptr)
   {
      motion.cell = editor.animation()->cell;
   }
   editor.edit("motion from video", [&] { editor.project().spine.animations.push_back(motion); });
   editor.selectAnimation(static_cast<int>(editor.project().spine.animations.size()) - 1);
   editor.showStatus("New animation " + motion.name + ": " + std::to_string(keyCount(motion)) + " keys to clean up");
}

MotionFromVideoDialog::VideoRegion MotionFromVideoDialog::regionOfPerson(const TrackedClip& clip)
{
   const double width = clip.track.videoWidth;
   const double height = clip.track.videoHeight;
   VideoRegion region{{width, height}, {0, 0}};
   for (const BodyFrame& body : clip.track.frames)
   {
      for (const JointSample& joint : body.joints)
      {
         if (isSeen(joint))
         {
            region.from = {std::min(region.from.x, joint.position.x), std::min(region.from.y, joint.position.y)};
            region.to = {std::max(region.to.x, joint.position.x), std::max(region.to.y, joint.position.y)};
         }
      }
   }
   if ((region.to.x <= region.from.x) || (region.to.y <= region.from.y))
   {
      return {{0, 0}, {width, height}};
   }
   const Vec2 margin = (region.to - region.from) * regionMargin;
   return {
      {std::max(0.0, region.from.x - margin.x), std::max(0.0, region.from.y - margin.y)},
      {std::min(width, region.to.x + margin.x), std::min(height, region.to.y + margin.y)},
   };
}

int MotionFromVideoDialog::shownVideoFrame() const
{
   const int last = static_cast<int>(_clip->frames.size()) - 1;
   return std::clamp(static_cast<int>(std::lround(_shownSeconds * _clip->track.framesPerSecond)), 0, last);
}

double MotionFromVideoDialog::shownAnimationFrame() const
{
   const double frame = (_shownSeconds - _startSeconds) * _framesPerSecond;
   return std::clamp(frame, 0.0, static_cast<double>(std::max(0, _baked.lastKeyFrame())));
}

int MotionFromVideoDialog::animationFrameCount() const
{
   return _baked.frameCount;
}
