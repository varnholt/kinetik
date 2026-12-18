#include "editor/motion_path_overlay.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "core/motion_path.h"
#include "core/physics.h"
#include "editor/editor.h"

namespace
{
constexpr float frameDotRadius = 2.5f;
constexpr float keyDotRadius = 5.0f;
constexpr float currentRingRadius = 8.0f;
constexpr float hoverRingRadius = 9.0f;
constexpr float dotHitDistance = 8.0f;
constexpr float lineWidth = 1.5f;
constexpr float ringWidth = 2.0f;
constexpr int nearAlpha = 240;
constexpr int farAlpha = 45;
const ImVec4 earlierColor{1.0f, 0.62f, 0.32f, 1.0f};  // warm, like the onion skin's earlier frames
const ImVec4 laterColor{0.38f, 0.82f, 1.0f, 1.0f};
const ImU32 currentColor = IM_COL32(255, 220, 80, 255);
const ImU32 hoverColor = IM_COL32(255, 255, 255, 255);
const ImU32 eveningColor = IM_COL32(170, 255, 140, 255);

// Earlier frames warm, later ones cool, fading with their distance from the current frame.
ImU32 frameColor(int frame, int current, int frameCount)
{
   const int distance = std::abs(frame - current);
   const float fade = 1.0f - (static_cast<float>(distance) / static_cast<float>(std::max(frameCount, 1)));
   const int alpha = farAlpha + static_cast<int>(static_cast<float>(nearAlpha - farAlpha) * fade * fade);
   ImVec4 color = (frame < current) ? earlierColor : laterColor;
   color.w = static_cast<float>(alpha) / 255.0f;
   return ImGui::ColorConvertFloat4ToU32(color);
}
}  // namespace

bool MotionPathOverlay::isShown(Editor& editor) const
{
   return editor.view.showMotionPath && (editor.selectedBone() >= 0) && (editor.animation() != nullptr) &&
          (editor.animation()->frameCount > 0);
}

// The final pose of every frame: sway and constraints included, as the exports render it.
std::vector<Vec2> MotionPathOverlay::trail(Editor& editor) const
{
   const std::vector<Pose>& swayed = editor.swayedFrames();
   const std::vector<Pose> poses = swayed.empty() ? framePoses(editor.rig(), *editor.animation()) : swayed;
   return motionTrail(editor.rig(), poses, editor.selectedBone());
}

void MotionPathOverlay::draw(Editor& editor, ImDrawList* draw, const StageMapping& stage)
{
   if (!isShown(editor))
   {
      return;
   }
   const std::vector<Vec2> points = trail(editor);
   const std::set<int> keyed = keyedPathFrames(editor.rig(), *editor.animation(), editor.selectedBone());
   const int current = editor.frame();
   const int count = static_cast<int>(points.size());
   const bool isEvening = _drag && _drag->isEvening;
   const int evenFrom = isEvening ? std::min(_drag->frame, _hoverFrame) : -1;
   const int evenTo = isEvening ? std::max(_drag->frame, _hoverFrame) : -1;
   for (int f = 1; f < count; ++f)
   {
      const bool isInRange = isEvening && (f > evenFrom) && (f <= evenTo);
      draw->AddLine(
         stage.toScreen(points[f - 1]), stage.toScreen(points[f]), isInRange ? eveningColor : frameColor(f, current, count), lineWidth
      );
   }
   for (int f = 0; f < count; ++f)
   {
      const ImVec2 dot = stage.toScreen(points[f]);
      const bool isKey = keyed.contains(f);
      const bool isInRange = isEvening && (f >= evenFrom) && (f <= evenTo);
      draw->AddCircleFilled(dot, isKey ? keyDotRadius : frameDotRadius, isInRange ? eveningColor : frameColor(f, current, count));
      if (f == current)
      {
         draw->AddCircle(dot, currentRingRadius, currentColor, 0, ringWidth);
      }
      if (f == _hoverFrame)
      {
         draw->AddCircle(dot, hoverRingRadius, hoverColor, 0, ringWidth);
      }
   }
}

int MotionPathOverlay::dotUnderMouse(Editor& editor, const StageMapping& stage) const
{
   const std::vector<Vec2> points = trail(editor);
   const ImVec2 mouse = ImGui::GetMousePos();
   int best = -1;
   float bestDistance = dotHitDistance;
   for (int f = 0; f < static_cast<int>(points.size()); ++f)
   {
      const ImVec2 dot = stage.toScreen(points[f]);
      const float distance = std::hypot(mouse.x - dot.x, mouse.y - dot.y);
      // The current frame wins a tie: it is the dot the artist looks at.
      if ((distance < bestDistance) || ((distance <= bestDistance) && (f == editor.frame())))
      {
         bestDistance = distance;
         best = f;
      }
   }
   return best;
}

bool MotionPathOverlay::handleMouse(Editor& editor, const StageMapping& stage, bool isCanvasHovered)
{
   if (!isShown(editor))
   {
      _drag.reset();
      _hoverFrame = -1;
      return false;
   }
   if (_drag)
   {
      continueDrag(editor, stage);
      return true;
   }
   _hoverFrame = isCanvasHovered ? dotUnderMouse(editor, stage) : -1;
   if (_hoverFrame < 0)
   {
      return false;
   }
   ImGui::SetTooltip(
      "Frame %d: drag to move this pose%s. Alt-drag to another dot to even out the spacing.",
      _hoverFrame,
      keyedPathFrames(editor.rig(), *editor.animation(), editor.selectedBone()).contains(_hoverFrame) ? "" : " (keys it)"
   );
   if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      startDrag(editor, _hoverFrame);
   }
   return true;
}

void MotionPathOverlay::startDrag(Editor& editor, int frame)
{
   const Rig& rig = editor.rig();
   const int bone = editor.selectedBone();
   Drag drag;
   drag.frame = frame;
   drag.isEvening = ImGui::GetIO().KeyAlt;
   if (!drag.isEvening)
   {
      const Vec2 keyed = trackedPoint(rig, solveWorld(rig, samplePose(rig, *editor.animation(), frame)), bone);
      drag.swayOffset = trail(editor)[frame] - keyed;
      drag.startAnimation = *editor.animation();
      editor.beginEdit("move motion path of " + rig.bones[bone].name);
      editor.setFrame(frame);
   }
   _drag = drag;
}

void MotionPathOverlay::continueDrag(Editor& editor, const StageMapping& stage)
{
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      if (_drag->isEvening)
      {
         finishEvening(editor, dotUnderMouse(editor, stage));
      }
      _drag.reset();
      return;
   }
   if (_drag->isEvening)
   {
      const int hovered = dotUnderMouse(editor, stage);
      _hoverFrame = (hovered >= 0) ? hovered : _drag->frame;
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x == 0) && (io.MouseDelta.y == 0))
   {
      return;
   }
   // Each move starts again from the animation before the drag, so the drag stays one change.
   Animation& animation = *editor.animation();
   animation = _drag->startAnimation;
   movePathPoint(editor.rig(), animation, _drag->frame, editor.selectedBone(), stage.toRig(io.MousePos) - _drag->swayOffset);
   editor.documentChanged();
}

void MotionPathOverlay::finishEvening(Editor& editor, int lastFrame)
{
   const int from = std::min(_drag->frame, lastFrame);
   const int to = std::max(_drag->frame, lastFrame);
   if ((lastFrame < 0) || (to - from < 2))
   {
      editor.showStatus("Alt-drag from one dot to another at least two frames away to even out the spacing");
      return;
   }
   const int bone = editor.selectedBone();
   editor.edit("even out motion path spacing", [&] { evenOutPathSpacing(editor.rig(), *editor.animation(), bone, from, to); });
   editor.showStatus("Evened out the spacing from frame " + std::to_string(from) + " to " + std::to_string(to));
}
