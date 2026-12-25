#include "editor/preview_panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "pixel/frame_renderer.h"

namespace
{
constexpr double defaultMixSeconds = 0.2;
constexpr float maxMixSeconds = 2.0f;
constexpr float mixDragSpeed = 0.01f;
constexpr float mixFieldWidth = 64.0f;
constexpr float minSpeed = 0.1f;
constexpr float maxSpeed = 4.0f;
constexpr float speedDragSpeed = 0.01f;
constexpr float speedFieldWidth = 56.0f;
constexpr float nameFieldWidth = 200.0f;
constexpr float minimumStageHeight = 80.0f;
constexpr float minimumStageShare = 0.35f;  // of the panel height; with many tracks, the tracks scroll
constexpr double minimumArtScale = 0.01;    // keeps the smooth canvas a pixel or more in a tiny panel

const std::vector<Animation>& animationsOf(Editor& editor)
{
   return editor.project().spine.animations;
}

MixTrack trackOf(int animation)
{
   return {{{animation, defaultMixSeconds}}, 1.0};
}

// A mix of the animation selected in the editor, on one track.
MixSetup mixOfSelectedAnimation(Editor& editor)
{
   return {"", {trackOf(std::max(0, editor.animationIndex()))}, 1.0};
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

// The animations a mix plays, each once, in list order.
std::vector<int> animationsPlayedBy(const MixSetup& mix, const std::vector<Animation>& animations)
{
   std::vector<int> played;
   for (const MixTrack& track : mix.tracks)
   {
      for (const MixStep& step : track.steps)
      {
         if ((step.animation >= 0) && (step.animation < static_cast<int>(animations.size())))
         {
            played.push_back(step.animation);
         }
      }
   }
   std::ranges::sort(played);
   const auto repeated = std::ranges::unique(played);
   played.erase(repeated.begin(), repeated.end());
   return played;
}
}  // namespace

void PreviewPanel::show(Editor& editor, const std::vector<MixTrack>& tracks, double seconds)
{
   std::vector<MixSetup>& mixes = editor.project().mixSetups;
   mixes.push_back({"", tracks, 1.0});
   _selectedMix = mixes.size() - 1;
   _isTabSelectRequested = true;
   _seconds = seconds;
   _isPlaying = false;
   editor.bringToFront(windowName);
}

MixSetup PreviewPanel::shownMix(Editor& editor) const
{
   const std::vector<MixSetup>& mixes = editor.project().mixSetups;
   return mixes.empty() ? mixOfSelectedAnimation(editor) : mixes[std::min(_selectedMix, mixes.size() - 1)];
}

MixSetup& PreviewPanel::storedMix(Editor& editor)
{
   std::vector<MixSetup>& mixes = editor.project().mixSetups;
   if (mixes.empty())
   {
      mixes.push_back(mixOfSelectedAnimation(editor));
   }
   _selectedMix = std::min(_selectedMix, mixes.size() - 1);
   return mixes[_selectedMix];
}

void PreviewPanel::changeMix(Editor& editor, const char* label, const std::function<void(MixSetup&)>& change)
{
   editor.editMixes(label, [&] { change(storedMix(editor)); });
}

void PreviewPanel::dragMix(Editor& editor, bool isChanged, const char* label, const std::function<void(MixSetup&)>& change)
{
   if (ImGui::IsItemActivated())
   {
      _isDragRecorded = false;
   }
   if (!isChanged)
   {
      return;
   }
   if (!_isDragRecorded)
   {
      editor.beginEdit(label);
      _isDragRecorded = true;
   }
   change(storedMix(editor));
   editor.markUnsaved();
}

void PreviewPanel::draw(Editor& editor)
{
   const bool isOpen = ImGui::Begin(windowName);
   if (!isOpen || animationsOf(editor).empty())
   {
      if (isOpen)
      {
         ui::emptyState(ICON_FA_LAYER_GROUP, "No animations yet");
      }
      ImGui::End();
      return;
   }
   drawMixTabs(editor);
   // A copy: the buttons below may change the stored mix while it is drawn.
   const MixSetup mix = shownMix(editor);
   advance(editor, mix);
   drawTransport(editor, mix);
   // The stage takes what the track controls leave, so all of them stay in view.
   const float spacing = ImGui::GetStyle().ItemSpacing.y;
   const float available = ImGui::GetContentRegionAvail().y;
   const float stageHeight = std::max({theme::px(minimumStageHeight), available * minimumStageShare, available - _tracksHeight - spacing});
   drawStage(editor, mix, stageHeight);
   drawTracks(editor, mix);
   ImGui::End();
}

void PreviewPanel::drawMixTabs(Editor& editor)
{
   if (!ImGui::BeginTabBar("mixes", ImGuiTabBarFlags_FittingPolicyScroll))
   {
      return;
   }
   const std::vector<MixSetup>& mixes = editor.project().mixSetups;
   _selectedMix = std::min(_selectedMix, mixes.empty() ? size_t{0} : mixes.size() - 1);
   if (mixes.empty())
   {
      const std::string label = mixLabel(shownMix(editor), animationsOf(editor)) + "###draft";
      if (ImGui::BeginTabItem(label.c_str()))
      {
         ImGui::EndTabItem();
      }
      ui::tooltip("Change anything below and this mix is kept in the project");
   }
   std::optional<size_t> closed;
   for (size_t i = 0; i < mixes.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      bool isKept = true;
      const ImGuiTabItemFlags flags = (_isTabSelectRequested && (i == _selectedMix)) ? ImGuiTabItemFlags_SetSelected : 0;
      const std::string label = mixLabel(mixes[i], animationsOf(editor)) + "###mix";
      const bool isSelected = ImGui::BeginTabItem(label.c_str(), &isKept, flags);
      ui::tooltip("Double-click to rename; right-click to rename, duplicate or delete");
      // A requested tab may take a frame to come to the front; until then the request wins.
      if (isSelected && (i == _selectedMix))
      {
         _isTabSelectRequested = false;
      }
      else if (isSelected && !_isTabSelectRequested)
      {
         _selectedMix = i;
      }
      drawMixMenu(editor, i);
      if (isSelected)
      {
         ImGui::EndTabItem();
      }
      if (!isKept)
      {
         closed = i;
      }
      ImGui::PopID();
   }
   if (ImGui::TabItemButton(ICON_FA_PLUS, ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip))
   {
      addMix(editor, mixOfSelectedAnimation(editor));
   }
   ui::tooltip("New mix of the selected animation, saved with the project");
   ImGui::EndTabBar();
   if (closed)
   {
      deleteMix(editor, *closed);
   }
}

void PreviewPanel::drawMixMenu(Editor& editor, size_t index)
{
   if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
   {
      ImGui::OpenPopup("mix menu");
   }
   if (!ImGui::BeginPopupContextItem("mix menu"))
   {
      return;
   }
   const MixSetup mix = editor.project().mixSetups[index];
   if (ImGui::IsWindowAppearing())
   {
      std::snprintf(_nameText.data(), _nameText.size(), "%s", mix.name.c_str());
      ImGui::SetKeyboardFocusHere();
      _isTabSelectRequested = true;
   }
   // The menu's changes go to its own mix, which also becomes the shown one.
   _selectedMix = index;
   const MixSetup unnamed{"", mix.tracks, mix.speed};
   const std::string automaticName = mixLabel(unnamed, animationsOf(editor));
   ImGui::SetNextItemWidth(theme::px(nameFieldWidth));
   const bool isRenamed = ImGui::InputTextWithHint("##name", automaticName.c_str(), _nameText.data(), _nameText.size());
   dragMix(editor, isRenamed, "rename mix", [this](MixSetup& stored) { stored.name = _nameText.data(); });
   if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter))
   {
      ImGui::CloseCurrentPopup();
   }
   ui::hint("Leave empty to name it after its animations.");
   ImGui::Separator();
   if (ImGui::MenuItem(ICON_FA_COPY "  Duplicate"))
   {
      addMix(editor, mix);
   }
   if (ImGui::MenuItem(ICON_FA_TRASH "  Delete"))
   {
      deleteMix(editor, index);
   }
   ImGui::EndPopup();
}

void PreviewPanel::addMix(Editor& editor, const MixSetup& mix)
{
   editor.editMixes(
      "new mix",
      [&]
      {
         storedMix(editor);  // keeps the draft as the first mix
         editor.project().mixSetups.push_back(mix);
      }
   );
   _selectedMix = editor.project().mixSetups.size() - 1;
   _isTabSelectRequested = true;
   _seconds = 0;
}

void PreviewPanel::deleteMix(Editor& editor, size_t index)
{
   std::vector<MixSetup>& mixes = editor.project().mixSetups;
   if (index >= mixes.size())
   {
      return;
   }
   const std::string label = mixLabel(mixes[index], animationsOf(editor));
   editor.editMixes("delete mix", [&] { mixes.erase(mixes.begin() + static_cast<std::ptrdiff_t>(index)); });
   _selectedMix = std::min(_selectedMix, mixes.empty() ? size_t{0} : mixes.size() - 1);
   editor.showStatus("Deleted the mix " + label + " (Ctrl+Z brings it back)");
}

void PreviewPanel::advance(Editor& editor, const MixSetup& mix)
{
   if (!_isPlaying)
   {
      return;
   }
   _seconds += ImGui::GetIO().DeltaTime * mix.speed;
   const double length = mixSeconds(animationsOf(editor), mix.tracks);
   if (editor.view.repeatPlayback && (length > 0.0) && (_seconds >= length))
   {
      _seconds = std::fmod(_seconds, length);
   }
}

void PreviewPanel::drawTransport(Editor& editor, const MixSetup& mix)
{
   if (ui::iconButton(_isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY, _isPlaying ? "Pause the preview" : "Play the preview"))
   {
      _isPlaying = !_isPlaying;
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_BACKWARD_STEP, "Start over"))
   {
      _seconds = 0;
      _player.reset();  // the sway starts from rest again too
   }
   ImGui::SameLine();
   ImGui::AlignTextToFramePadding();
   ImGui::TextDisabled("%.2f s", _seconds);
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_REPEAT, editor.view.repeatPlayback, "Start over after the longest track"))
   {
      editor.view.repeatPlayback = !editor.view.repeatPlayback;
   }
   ImGui::SameLine();
   float speed = static_cast<float>(mix.speed);
   ImGui::SetNextItemWidth(theme::px(speedFieldWidth));
   const bool isSpeedChanged =
      ImGui::DragFloat("##speed", &speed, speedDragSpeed, minSpeed, maxSpeed, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
   dragMix(editor, isSpeedChanged, "mix speed", [speed](MixSetup& stored) { stored.speed = speed; });
   ui::tooltip("Speed of this mix; its GIF plays at this speed too");
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_FILM "  GIF"))
   {
      saveGif(editor, mix);
   }
   ui::tooltip("Save this mix as an animated GIF in the export folder, with the GIF scale and background of Export");
}

void PreviewPanel::saveGif(Editor& editor, const MixSetup& mix)
{
   const ExportReport report = exportMixGifs(editor.project(), {&mix}, editor.shownSkin());
   if (report.errors.empty())
   {
      editor.showStatus("Saved " + report.written.front().string());
   }
   else
   {
      editor.showError(report.errors.front());
   }
}

// Pixel art projects show the sprite at a whole zoom; the others the smooth art at the panel's size.
void PreviewPanel::drawStage(Editor& editor, const MixSetup& mix, float height)
{
   const ImVec2 available{ImGui::GetContentRegionAvail().x, height};
   const bool isPixelArt = makesPixelArt(editor.project().settings.exports);
   renderStageWhenChanged(editor, mix, available, isPixelArt);
   const Texture& shown = isPixelArt ? _sprite : _smoothArt;
   // Pixel art: the part of the cell the mix draws on, at the largest whole zoom that fits.
   const CellArea figure =
      isPixelArt ? figureInCell(editor.project(), artFraming(editor, mix), editor.cell()) : CellArea{0, 0, shown.width(), shown.height()};
   const ImVec2 figureSize{static_cast<float>(std::max(1, figure.width)), static_cast<float>(std::max(1, figure.height))};
   const float zoom = isPixelArt ? std::max(1.0f, std::floor(std::min(available.x / figureSize.x, available.y / figureSize.y))) : 1.0f;
   const ImVec2 size{figureSize.x * zoom, figureSize.y * zoom};
   const ImVec2 uvMin{
      static_cast<float>(figure.x) / std::max(1, shown.width()), static_cast<float>(figure.y) / std::max(1, shown.height())
   };
   const ImVec2 uvMax{
      static_cast<float>(figure.x + figure.width) / std::max(1, shown.width()),
      static_cast<float>(figure.y + figure.height) / std::max(1, shown.height())
   };
   const ImVec2 corner = ImGui::GetCursorScreenPos();
   ImDrawList* drawList = ImGui::GetWindowDrawList();
   drawList->AddRectFilled(corner, {corner.x + available.x, corner.y + available.y}, theme::color(theme::colors().raisedBackground));
   const ImVec2 imageCorner{corner.x + std::floor((available.x - size.x) / 2), corner.y + std::floor((available.y - size.y) / 2)};
   drawList->PushClipRect(corner, {corner.x + available.x, corner.y + available.y}, true);
   drawList->AddImage(shown.id(), imageCorner, {imageCorner.x + size.x, imageCorner.y + size.y}, uvMin, uvMax);
   drawList->PopClipRect();
   ImGui::Dummy(available);
}

// Renders only when what the stage shows changed. While the mix plays or the character is being
// changed, a quicker draft stands in; the full render follows once it is paused and settled.
void PreviewPanel::renderStageWhenChanged(Editor& editor, const MixSetup& mix, ImVec2 area, bool isPixelArt)
{
   const StageKey key{
      mix, _seconds, editor.revision(), editor.shownSkin(), isPixelArt, editor.cell(), static_cast<int>(area.x), static_cast<int>(area.y)
   };
   const bool isDraftWanted = !isPixelArt && (_isPlaying || editor.isChanging());
   if ((key == _renderedFor) && (!_isDraftShown || isDraftWanted))
   {
      return;
   }
   const Pose pose = mixPose(editor, mix);
   if (isPixelArt)
   {
      _sprite.upload(renderSprite(editor.project(), pose, editor.cell(), editor.shownSkin()));
   }
   else
   {
      const SmoothQuality quality = isDraftWanted ? SmoothQuality::Draft : SmoothQuality::Full;
      _smoothArt.upload(renderSmooth(editor.project(), pose, fittedFraming(editor, mix, area), editor.shownSkin(), quality));
   }
   _renderedFor = key;
   _isDraftShown = isDraftWanted;
}

Pose PreviewPanel::mixPose(Editor& editor, const MixSetup& mix)
{
   const bool isOutdated = !_player || (_playerTracks != mix.tracks) || (_playerRevision != editor.revision());
   if (isOutdated)
   {
      _player.emplace(editor.rig(), animationsOf(editor), mix.tracks);
      _playerTracks = mix.tracks;
      _playerRevision = editor.revision();
   }
   return _player->poseAt(_seconds);
}

const SmoothFraming& PreviewPanel::artFraming(Editor& editor, const MixSetup& mix)
{
   const std::vector<int> played = animationsPlayedBy(mix, animationsOf(editor));
   const FramingKey key{played, editor.shownSkin(), editor.revision()};
   // Framing goes through every frame of the mix: while the character keeps changing, the last
   // framing of the same animations serves until the changes stop.
   const bool isSameMix = (key.animations == _framedFor.animations) && (key.skin == _framedFor.skin);
   if ((key != _framedFor) && !(isSameMix && editor.isChanging()))
   {
      std::vector<const Animation*> animations;
      for (int animation : played)
      {
         animations.push_back(&animationsOf(editor)[animation]);
      }
      _artFraming = frameAnimations(editor.project(), animations, editor.shownSkin(), 1.0);
      _framedFor = key;
   }
   return _artFraming;
}

SmoothFraming PreviewPanel::fittedFraming(Editor& editor, const MixSetup& mix, ImVec2 area)
{
   const SmoothFraming& art = artFraming(editor, mix);
   const double factor = std::min(area.x / art.width, area.y / art.height);
   return scaledFraming(art, std::max(factor, minimumArtScale));
}

void PreviewPanel::drawTracks(Editor& editor, const MixSetup& mix)
{
   ImGui::BeginChild("tracks");
   for (size_t i = 0; i < mix.tracks.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      drawTrack(editor, mix.tracks[i], i);
      ImGui::PopID();
   }
   ImGui::Separator();
   if (ImGui::Button(ICON_FA_PLUS "  Add track"))
   {
      const int animation = std::max(0, editor.animationIndex());
      changeMix(editor, "add mix track", [animation](MixSetup& stored) { stored.tracks.push_back(trackOf(animation)); });
   }
   ui::tooltip("Play another animation on top, e.g. a punch over a run");
   _tracksHeight = ImGui::GetCursorPosY();  // in the content, so the same when scrolled
   ImGui::EndChild();
}

void PreviewPanel::drawTrack(Editor& editor, const MixTrack& track, size_t index)
{
   const std::vector<Animation>& animations = animationsOf(editor);
   const ImGuiStyle& style = ImGui::GetStyle();
   const float removeWidth = ImGui::GetFrameHeight();

   // One row per track for its name, strength and buttons, so the stage above keeps its room.
   ImGui::Separator();
   ImGui::AlignTextToFramePadding();
   ui::heading(("Track " + std::to_string(index + 1)).c_str());
   ImGui::SameLine();
   const char* thenLabel = ICON_FA_ARROW_DOWN "  Then";
   const float thenWidth = ImGui::CalcTextSize(thenLabel).x + style.FramePadding.x * 2;
   const float buttonsWidth = thenWidth + removeWidth + style.ItemSpacing.x * 2;
   if (index > 0)
   {
      float alpha = static_cast<float>(track.alpha);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonsWidth);
      const bool isStrengthChanged = ImGui::SliderFloat("##strength", &alpha, 0.0f, 1.0f, "strength %.2f");
      dragMix(editor, isStrengthChanged, "track strength", [index, alpha](MixSetup& stored) { stored.tracks[index].alpha = alpha; });
      ui::tooltip("A higher track takes over the bones it moves; strength blends it with the tracks below");
      ImGui::SameLine();
   }
   else
   {
      ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonsWidth + style.ItemSpacing.x);
   }
   if (ImGui::Button(thenLabel, {thenWidth, 0}))
   {
      const int animation = track.steps.empty() ? std::max(0, editor.animationIndex()) : track.steps.back().animation;
      const MixStep next{animation, defaultMixSeconds};
      changeMix(editor, "add mix animation", [index, next](MixSetup& stored) { stored.tracks[index].steps.push_back(next); });
   }
   ui::tooltip("Play another animation after the last one of this track, with a crossfade");
   if (index > 0)
   {
      ImGui::SameLine();
      if (ui::iconButton(ICON_FA_XMARK, "Remove this track"))
      {
         changeMix(
            editor,
            "remove mix track",
            [index](MixSetup& stored) { stored.tracks.erase(stored.tracks.begin() + static_cast<std::ptrdiff_t>(index)); }
         );
      }
   }

   for (size_t i = 0; i < track.steps.size(); ++i)
   {
      MixStep step = track.steps[i];
      ImGui::PushID(static_cast<int>(i));
      const float mixWidth = theme::px(mixFieldWidth);
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - mixWidth - removeWidth - style.ItemSpacing.x * 2);
      if (animationCombo("##animation", animations, &step.animation))
      {
         changeMix(editor, "change mix animation", [index, i, step](MixSetup& stored) { stored.tracks[index].steps[i] = step; });
      }
      ImGui::SameLine();
      if (i == 0)
      {
         ImGui::Dummy({mixWidth, ImGui::GetFrameHeight()});
      }
      else
      {
         ImGui::SetNextItemWidth(mixWidth);
         float mix = static_cast<float>(step.mixSeconds);
         const bool isMixChanged = ImGui::DragFloat("##mix", &mix, mixDragSpeed, 0.0f, maxMixSeconds, "mix %.2fs");
         dragMix(editor, isMixChanged, "crossfade", [index, i, mix](MixSetup& stored) { stored.tracks[index].steps[i].mixSeconds = mix; });
         ui::tooltip("Crossfade from the animation above, in seconds");
      }
      ImGui::SameLine();
      if (track.steps.size() == 1)
      {
         ImGui::Dummy({removeWidth, ImGui::GetFrameHeight()});
      }
      else if (ui::iconButton(ICON_FA_XMARK, "Remove this animation"))
      {
         changeMix(
            editor,
            "remove mix animation",
            [index, i](MixSetup& stored)
            {
               std::vector<MixStep>& steps = stored.tracks[index].steps;
               steps.erase(steps.begin() + static_cast<std::ptrdiff_t>(i));
            }
         );
      }
      ImGui::PopID();
   }
}
