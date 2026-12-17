#include "editor/preview_panel.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "pixel/frame_renderer.h"

namespace
{
constexpr double defaultMixSeconds = 0.2;
constexpr float maxMixSeconds = 2.0f;
constexpr float mixDragSpeed = 0.01f;
constexpr float mixFieldWidth = 64.0f;
constexpr float stageShare = 0.5f;  // of the panel height, above the track list
constexpr float minimumStageHeight = 80.0f;

const std::vector<Animation>& animationsOf(Editor& editor)
{
   return editor.project().spine.animations;
}

// The longest track: after it the preview starts over when playback repeats.
double longestTrackSeconds(const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks)
{
   double seconds = 0;
   for (const MixTrack& track : tracks)
   {
      seconds = std::max(seconds, trackSeconds(animations, track));
   }
   return seconds;
}

// A combo of all animations. Returns true when the choice changed.
bool animationCombo(const char* id, const std::vector<Animation>& animations, int* animation)
{
   const bool isValid = (*animation >= 0) && (*animation < static_cast<int>(animations.size()));
   bool isChanged = false;
   if (ImGui::BeginCombo(id, isValid ? animations[*animation].name.c_str() : "", ImGuiComboFlags_HeightLarge))
   {
      for (size_t i = 0; i < animations.size(); ++i)
      {
         const bool isSelected = (static_cast<int>(i) == *animation);
         if (ImGui::Selectable(animations[i].name.c_str(), isSelected))
         {
            *animation = static_cast<int>(i);
            isChanged = true;
         }
      }
      ImGui::EndCombo();
   }
   return isChanged;
}
}  // namespace

void PreviewPanel::show(const std::vector<MixTrack>& tracks, double seconds)
{
   _tracks = tracks;
   _seconds = seconds;
   _isPlaying = false;
   _isFocusRequested = true;
}

void PreviewPanel::draw(Editor& editor)
{
   if (_isFocusRequested)
   {
      ImGui::SetNextWindowFocus();
   }
   const bool isOpen = ImGui::Begin(windowName);
   // A docked tab only comes to the front once its dock is set up, so ask until it shows.
   _isFocusRequested = _isFocusRequested && !(isOpen && !ImGui::IsWindowAppearing());
   if (!isOpen || animationsOf(editor).empty())
   {
      if (isOpen)
      {
         ui::emptyState(ICON_FA_LAYER_GROUP, "No animations yet");
      }
      ImGui::End();
      return;
   }
   if (_tracks.empty())
   {
      addTrack(editor);
   }
   advance(editor);
   drawTransport(editor);
   const float stageHeight = std::max(theme::px(minimumStageHeight), ImGui::GetContentRegionAvail().y * stageShare);
   drawStage(editor, stageHeight);
   drawTracks(editor);
   ImGui::End();
}

void PreviewPanel::advance(Editor& editor)
{
   if (!_isPlaying)
   {
      return;
   }
   _seconds += ImGui::GetIO().DeltaTime * editor.view.playbackSpeed;
   const double length = longestTrackSeconds(animationsOf(editor), _tracks);
   if (editor.view.repeatPlayback && (length > 0.0) && (_seconds >= length))
   {
      _seconds = std::fmod(_seconds, length);
   }
}

void PreviewPanel::drawTransport(Editor& editor)
{
   if (ui::iconButton(_isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY, _isPlaying ? "Pause the preview" : "Play the preview"))
   {
      _isPlaying = !_isPlaying;
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_BACKWARD_STEP, "Start over"))
   {
      _seconds = 0;
   }
   ImGui::SameLine();
   ImGui::AlignTextToFramePadding();
   ImGui::TextDisabled("%.2f s", _seconds);
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_REPEAT, editor.view.repeatPlayback, "Start over after the longest track"))
   {
      editor.view.repeatPlayback = !editor.view.repeatPlayback;
   }
}

void PreviewPanel::drawStage(Editor& editor, float height)
{
   const Pose pose = mixTracks(editor.rig(), animationsOf(editor), _tracks, _seconds);
   _sprite.upload(renderSprite(editor.project(), pose, editor.cell()));

   const ImVec2 available{ImGui::GetContentRegionAvail().x, height};
   const float zoom = std::max(1.0f, std::floor(std::min(available.x / _sprite.width(), available.y / _sprite.height())));
   const ImVec2 size{_sprite.width() * zoom, _sprite.height() * zoom};
   const ImVec2 corner = ImGui::GetCursorScreenPos();
   ImDrawList* drawList = ImGui::GetWindowDrawList();
   drawList->AddRectFilled(corner, {corner.x + available.x, corner.y + available.y}, theme::color(theme::raisedBackground));
   const ImVec2 imageCorner{corner.x + std::floor((available.x - size.x) / 2), corner.y + std::floor((available.y - size.y) / 2)};
   drawList->AddImage(_sprite.id(), imageCorner, {imageCorner.x + size.x, imageCorner.y + size.y});
   ImGui::Dummy(available);
}

void PreviewPanel::drawTracks(Editor& editor)
{
   ImGui::BeginChild("tracks");
   for (size_t i = 0; i < _tracks.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      drawTrack(editor, i);
      ImGui::PopID();
   }
   if (_tracks.size() > 1)
   {
      ui::hint("A higher track takes over the bones it moves; strength blends it with the tracks below.");
   }
   if (ImGui::Button(ICON_FA_PLUS "  Add track"))
   {
      addTrack(editor);
   }
   ui::tooltip("Play another animation on top, e.g. a punch over a run");
   ImGui::EndChild();
}

void PreviewPanel::drawTrack(Editor& editor, size_t index)
{
   MixTrack& track = _tracks[index];
   const std::vector<Animation>& animations = animationsOf(editor);
   const ImGuiStyle& style = ImGui::GetStyle();
   const float removeWidth = ImGui::GetFrameHeight();

   ImGui::Separator();
   ui::heading(("Track " + std::to_string(index + 1)).c_str());
   if (index > 0)
   {
      ImGui::SameLine();
      float alpha = static_cast<float>(track.alpha);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - removeWidth - style.ItemSpacing.x);
      if (ImGui::SliderFloat("##strength", &alpha, 0.0f, 1.0f, "strength %.2f"))
      {
         track.alpha = alpha;
      }
      ImGui::SameLine();
      if (ui::iconButton(ICON_FA_XMARK, "Remove this track"))
      {
         _tracks.erase(_tracks.begin() + static_cast<std::ptrdiff_t>(index));
         return;
      }
   }

   for (size_t i = 0; i < track.steps.size(); ++i)
   {
      MixStep& step = track.steps[i];
      ImGui::PushID(static_cast<int>(i));
      const float mixWidth = theme::px(mixFieldWidth);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - mixWidth - removeWidth - style.ItemSpacing.x * 2);
      animationCombo("##animation", animations, &step.animation);
      ImGui::SameLine();
      if (i == 0)
      {
         ImGui::Dummy({mixWidth, ImGui::GetFrameHeight()});
      }
      else
      {
         ImGui::SetNextItemWidth(mixWidth);
         float mix = static_cast<float>(step.mixSeconds);
         if (ImGui::DragFloat("##mix", &mix, mixDragSpeed, 0.0f, maxMixSeconds, "mix %.2fs"))
         {
            step.mixSeconds = mix;
         }
         ui::tooltip("Crossfade from the animation above, in seconds");
      }
      ImGui::SameLine();
      if (track.steps.size() == 1)
      {
         ImGui::Dummy({removeWidth, ImGui::GetFrameHeight()});
      }
      else if (ui::iconButton(ICON_FA_XMARK, "Remove this animation"))
      {
         track.steps.erase(track.steps.begin() + static_cast<std::ptrdiff_t>(i));
         ImGui::PopID();
         return;
      }
      ImGui::PopID();
   }
   if (ImGui::Button(ICON_FA_ARROW_DOWN "  Then"))
   {
      track.steps.push_back({track.steps.back().animation, defaultMixSeconds});
   }
   ui::tooltip("Play another animation after this one, with a crossfade");
}

void PreviewPanel::addTrack(Editor& editor)
{
   const int animation = std::max(0, editor.animationIndex());
   _tracks.push_back({{{animation, defaultMixSeconds}}, 1.0});
}
