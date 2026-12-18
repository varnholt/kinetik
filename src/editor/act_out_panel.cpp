#include "editor/act_out_panel.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

#include <IconsFontAwesome6.h>

#include "core/cycle_tools.h"
#include "editor/editor.h"
#include "editor/live_camera_panel.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr int countInBeats = 3;
constexpr double secondsPerCountInBeat = 0.6;
constexpr float percent = 100.0f;
constexpr float labelWidth = 90.0f;
constexpr float sliderWidth = 160.0f;
constexpr float stageFrameThickness = 3.0f;
constexpr float trailThickness = 2.0f;
constexpr float countInFontScale = 4.0f;
constexpr float indicatorRadius = 6.0f;
constexpr float indicatorMargin = 18.0f;
constexpr float windowMargin = 20.0f;
constexpr float windowTop = 60.0f;

struct SpeedChoice
{
   const char* label;
   float speed;
};

constexpr SpeedChoice speedChoices[] = {{"25 %", 0.25f}, {"50 %", 0.5f}, {"100 %", 1.0f}};

// The names of the bones a take moved, for the undo label.
std::string boneNames(const Rig& rig, const PerformanceTake& take)
{
   std::string names;
   for (const auto& [bone, frames] : take.bones)
   {
      names += (names.empty() ? "" : ", ") + rig.bones[static_cast<size_t>(bone)].name;
   }
   return names;
}
}  // namespace

void Editor::registerActOutCommands()
{
   addCommand(
      actOutCommand::record,
      "Shift+R",
      ImGuiMod_Shift | ImGuiKey_R,
      [this]
      {
         if (_actOutPanel->isActive())
         {
            _actOutPanel->stop(*this);
            return;
         }
         // with the live camera following someone, they perform; else the mouse does
         _actOutPanel->start(*this, true, _liveCameraPanel->isFollowing() ? ActOutPanel::Performer::Camera : ActOutPanel::Performer::Mouse);
      },
      [this] { return animation() != nullptr; },
      CommandContext::Animating
   );
}

void ActOutPanel::start(Editor& editor, bool withCountIn, Performer performer)
{
   if (isActive() || (editor.animation() == nullptr))
   {
      return;
   }
   _performer = performer;
   _recordedAnimation = editor.animationIndex();
   _speedBefore = editor.view.playbackSpeed;
   editor.view.playbackSpeed = speed();
   if (editor.isPlaying())
   {
      editor.togglePlay();
   }
   editor.setFrame(0);
   _beforeLastTake.reset();
   if (withCountIn)
   {
      _stage = Stage::CountIn;
      _countInEnd = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                          std::chrono::duration<double>(countInBeats * secondsPerCountInBeat)
                                                       );
      return;
   }
   startRecording(editor);
}

void ActOutPanel::startRecording(Editor& editor)
{
   _stage = Stage::Recording;
   editor.togglePlay();
   beginPass(editor);
}

void ActOutPanel::stop(Editor& editor)
{
   if (_stage == Stage::Recording)
   {
      finishPass(editor);
      if (editor.isPlaying())
      {
         editor.togglePlay();
      }
   }
   _stage = Stage::Idle;
   _trail.clear();
   editor.view.playbackSpeed = _speedBefore;
}

void ActOutPanel::beginPass(Editor& editor)
{
   _take = {};
   _trail.clear();
   _beforePass = recordedAnimation(editor);
   _previousFrame = editor.frame();
}

Animation& ActOutPanel::recordedAnimation(Editor& editor) const
{
   return editor.project().spine.animations[static_cast<size_t>(_recordedAnimation)];
}

void ActOutPanel::capture(Editor& editor, const Pose& pose, const std::vector<int>& draggedBones, const std::vector<int>& ikConstraints)
{
   if (!isRecording() || draggedBones.empty() || (editor.animationIndex() != _recordedAnimation))
   {
      return;
   }
   const int frame = editor.frame();
   _take.capture(frame, pose, draggedBones, ikConstraints);
   if (_performer == Performer::Mouse)
   {
      const int shown = draggedBones.front();
      _trail.push_back(solveWorld(editor.rig(), pose).tip(shown, editor.rig().bones[static_cast<size_t>(shown)].length));
   }
   // shown at once; the pass keeps a copy of the animation from before, so these keys are dropped
   // again when the take is written as a whole
   Animation& animation = recordedAnimation(editor);
   for (const int bone : draggedBones)
   {
      keyBone(editor.rig(), animation, frame, bone, pose.bones[static_cast<size_t>(bone)]);
   }
   for (const int constraint : ikConstraints)
   {
      setKey(animation.ik[constraint], frame, pose.ik[static_cast<size_t>(constraint)]);
      findKey(animation.ik[constraint], frame)->curve = {CurveType::Stepped};
   }
   editor.documentChanged();
}

void ActOutPanel::finishPass(Editor& editor)
{
   if (_take.isEmpty() || !_beforePass)
   {
      return;
   }
   Animation& animation = recordedAnimation(editor);
   animation = *_beforePass;
   _beforeLastTake = *_beforePass;
   _lastTake = std::move(_take);
   _take = {};
   const std::string label =
      (_performer == Performer::Camera) ? std::string("act out with the camera") : "act out " + boneNames(editor.rig(), _lastTake);
   editor.edit(label, [&] { _lastKeyCount = writeTake(editor.rig(), animation, _lastTake, _cleanup); });
   _revisionAfterLastTake = editor.revision();
   _beforePass = animation;
   const char* next = (_performer == Performer::Camera) ? "Act again on the next loop" : "Drag another limb on the next loop";
   editor.showStatus("Recorded " + std::to_string(_lastKeyCount) + " keys. " + next + ", or press Shift+R to stop");
}

bool ActOutPanel::canCleanUpLastPass(const Editor& editor) const
{
   return !isActive() && _beforeLastTake && (editor.animationIndex() == _recordedAnimation) &&
          (editor.revision() == _revisionAfterLastTake);
}

void ActOutPanel::cleanUpLastPass(Editor& editor, const TakeCleanup& cleanup)
{
   _cleanup = cleanup;
   if (!canCleanUpLastPass(editor))
   {
      return;
   }
   Animation& animation = recordedAnimation(editor);
   animation = *_beforeLastTake;
   _lastKeyCount = writeTake(editor.rig(), animation, _lastTake, _cleanup);
   editor.documentChanged();
   _revisionAfterLastTake = editor.revision();
}

double ActOutPanel::countInSecondsLeft() const
{
   return std::chrono::duration<double>(_countInEnd - std::chrono::steady_clock::now()).count();
}

void ActOutPanel::update(Editor& editor)
{
   if ((_stage != Stage::Idle) && ((editor.animationIndex() != _recordedAnimation) || editor.isRigMode()))
   {
      stop(editor);
      return;
   }
   if ((_stage == Stage::CountIn) && (countInSecondsLeft() <= 0))
   {
      startRecording(editor);
      return;
   }
   if (_stage != Stage::Recording)
   {
      return;
   }
   if (!editor.isPlaying())
   {
      stop(editor);
      return;
   }
   // a pass ends where the playback starts over (ping-pong runs back down to the first frame)
   const int frame = editor.frame();
   const bool isPingPong = (editor.animation()->loopMode == LoopMode::PingPong);
   const bool startedOver = isPingPong ? ((frame == 0) && (_previousFrame != 0)) : (frame < _previousFrame);
   _previousFrame = frame;
   if (startedOver)
   {
      finishPass(editor);
      beginPass(editor);
   }
}

void ActOutPanel::draw(Editor& editor)
{
   update(editor);
   if (isActive() || canCleanUpLastPass(editor))
   {
      drawWindow(editor);
   }
}

void ActOutPanel::drawWindow(Editor& editor)
{
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   // over the top of the right-hand previews, so the stage stays free to drag on
   ImGui::SetNextWindowPos(
      {viewport->WorkPos.x + viewport->WorkSize.x - theme::px(windowMargin), viewport->WorkPos.y + theme::px(windowTop)},
      ImGuiCond_FirstUseEver,
      {1, 0}
   );
   if (!ImGui::Begin(title(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse))
   {
      ImGui::End();
      return;
   }
   if (isActive())
   {
      ImGui::TextColored(theme::record, ICON_FA_CIRCLE " %s", isRecording() ? "Recording" : "Get ready");
      ui::hint(
         (_performer == Performer::Camera)
            ? "Move in front of the camera while it plays. Each loop records the parts that follow you; the rest keeps playing."
            : "Drag a bone, a hand or a foot while it plays. Each loop records what you drag; the rest keeps playing."
      );
      if (ui::beginProperties("act out", theme::px(labelWidth)))
      {
         ui::property("Speed", "Slower playback gives more control; the keys still play at full speed.");
         for (const SpeedChoice& choice : speedChoices)
         {
            if (ImGui::RadioButton(choice.label, speed() == choice.speed))
            {
               _speeds[static_cast<size_t>(_performer)] = choice.speed;
               editor.view.playbackSpeed = choice.speed;
            }
            ImGui::SameLine();
         }
         ImGui::NewLine();
         ui::endProperties();
      }
      if (ImGui::Button(ICON_FA_STOP "  Stop"))
      {
         stop(editor);
      }
      ui::tooltip("Stop recording", "Shift+R");
      ImGui::End();
      return;
   }
   ImGui::Text("%d keys recorded", _lastKeyCount);
   TakeCleanup cleanup = _cleanup;
   bool changed = false;
   if (ui::beginProperties("clean up", theme::px(labelWidth)))
   {
      ui::property("Detail", "Left: only the big moves, few keys. Right: every nuance, many keys.");
      float detail = static_cast<float>(cleanup.detail) * percent;
      ImGui::SetNextItemWidth(theme::px(sliderWidth));
      if (ImGui::SliderFloat("##detail", &detail, 0, percent, "%.0f %%"))
      {
         cleanup.detail = detail / percent;
         changed = true;
      }
      ui::property("Smoothing", "Takes out the shake of the hand.");
      float smoothing = static_cast<float>(cleanup.smoothing) * percent;
      ImGui::SetNextItemWidth(theme::px(sliderWidth));
      if (ImGui::SliderFloat("##smoothing", &smoothing, 0, percent, "%.0f %%"))
      {
         cleanup.smoothing = smoothing / percent;
         changed = true;
      }
      ui::endProperties();
   }
   if (changed)
   {
      cleanUpLastPass(editor, cleanup);
   }
   if (ui::primaryButton("Done"))
   {
      _beforeLastTake.reset();
   }
   ImGui::End();
}

void ActOutPanel::drawStageOverlay(ImDrawList* draw, const StageMapping& stage) const
{
   if (!isActive())
   {
      return;
   }
   const ImVec2 min = draw->GetClipRectMin();
   const ImVec2 max = draw->GetClipRectMax();
   const ImU32 red = theme::color(theme::record);
   const float inset = theme::px(stageFrameThickness) * 0.5f;
   draw->AddRect({min.x + inset, min.y + inset}, {max.x - inset, max.y - inset}, red, 0, 0, theme::px(stageFrameThickness));
   const ImVec2 indicator{min.x + theme::px(indicatorMargin), max.y - theme::px(indicatorMargin)};
   draw->AddCircleFilled(indicator, theme::px(indicatorRadius), red);
   draw->AddText({indicator.x + theme::px(indicatorMargin), indicator.y - ImGui::GetFontSize() * 0.5f}, red, "REC");
   if (_stage == Stage::CountIn)
   {
      const int beat = std::clamp(static_cast<int>(std::ceil(countInSecondsLeft() / secondsPerCountInBeat)), 1, countInBeats);
      const std::string text = std::to_string(beat);
      const float size = ImGui::GetFontSize() * countInFontScale;
      const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
      draw->AddText(ImGui::GetFont(), size, {(min.x + max.x - extent.x) * 0.5f, (min.y + max.y - extent.y) * 0.5f}, red, text.c_str());
      return;
   }
   std::vector<ImVec2> points;
   for (const Vec2 point : _trail)
   {
      points.push_back(stage.toScreen(point));
   }
   if (points.size() >= 2)
   {
      draw->AddPolyline(points.data(), static_cast<int>(points.size()), red, ImDrawFlags_None, theme::px(trailThickness));
   }
}
