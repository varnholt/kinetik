#include "editor/copy_animations_dialog.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <IconsFontAwesome6.h>

#include "core/pose.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "io/utf8_path.h"
#include "pixel/frame_renderer.h"

namespace
{
constexpr float dialogWidth = 1180.0f;
constexpr float dialogHeight = 760.0f;
constexpr float viewportShare = 0.92f;
constexpr float settingsWidth = 380.0f;
constexpr float labelWidth = 150.0f;
constexpr float buttonWidth = 110.0f;
constexpr float applyWidth = 160.0f;
constexpr float previewComboWidth = 220.0f;
constexpr float minimumPaneHeight = 120.0f;
constexpr float notesLines = 4.0f;
constexpr size_t maxAnimationRows = 8;
constexpr float pickDistance = 10.0f;
constexpr float lineWidth = 2.5f;
constexpr float pickedLineWidth = 4.0f;
constexpr float captionInset = 8.0f;

const char* const noMatch = "(none: keeps its pose)";

const char* reasonText(BoneMatchReason reason)
{
   switch (reason)
   {
      case BoneMatchReason::Name:
         return "Matched by its name";
      case BoneMatchReason::SimilarName:
         return "Matched by a name for the same body part and side";
      case BoneMatchReason::Hierarchy:
         return "Matched by its place in the skeleton and its direction";
      case BoneMatchReason::IkTarget:
         return "Matched as the target of a matched IK chain";
      case BoneMatchReason::Position:
         return "Matched by where it is drawn, below the match of its parent";
      case BoneMatchReason::Picked:
         return "Chosen by hand";
      case BoneMatchReason::None:
         break;
   }
   return "No match: this bone keeps its setup pose";
}

// A character's bones as lines over its pane.
struct BoneLines
{
   const Rig& rig;
   const Pose& pose;
   Affine canvas;  // rig space to picture pixels
   PaneView view;
   int pickedBone = -1;  // drawn thicker, in the key colour
};

// Draws the bones over a pane, coloured by `colourOf`, and returns the bone under the mouse, or
// -1. IK targets are left out: they follow their chains.
int drawBoneLines(const BoneLines& lines, bool isPaneHovered, const std::function<ImVec4(int)>& colourOf)
{
   const Rig& rig = lines.rig;
   const PaneView& view = lines.view;
   const Affine& canvas = lines.canvas;
   const WorldPose world = solveWorld(rig, lines.pose);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 mouse = ImGui::GetIO().MousePos;
   int hovered = -1;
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
      const bool isPicked = bone == lines.pickedBone;
      draw->AddLine(a, b, theme::color(isPicked ? theme::colors().key : colourOf(bone)), theme::px(isPicked ? pickedLineWidth : lineWidth));
      const float distance = distanceToSegment(mouse, a, b);
      if (isPaneHovered && (distance < hoveredDistance))
      {
         hovered = bone;
         hoveredDistance = distance;
      }
   }
   return hovered;
}

// Shows `image` fitted into the pane at `min`, with a caption in its corner; returns where it went.
PaneView showInPane(Texture& texture, ImVec2 min, ImVec2 size, const char* caption)
{
   PaneView view;
   view.corner = fitIntoPane(min, size, texture.width(), texture.height(), view.scale);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddImage(texture.id(), view.corner, {view.corner.x + texture.width() * view.scale, view.corner.y + texture.height() * view.scale});
   draw->AddText({min.x + theme::px(captionInset), min.y + theme::px(captionInset)}, theme::color(theme::colors().textDim), caption);
   return view;
}
}  // namespace

CopyAnimationsDialog::CopyAnimationsDialog() = default;

void CopyAnimationsDialog::open(const std::filesystem::path& character)
{
   _openRequested = true;
   _requestedPath = character;
   _isMappingStale = true;  // this character may have changed since the last time
}

void CopyAnimationsDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
      if (!_requestedPath.empty())
      {
         loadSource(_requestedPath);
         _requestedPath.clear();
      }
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
   matchIfNeeded(editor);
   transferIfNeeded(editor);
   drawSource();
   ImGui::Spacing();
   const float buttonsHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
   const float bodyHeight = ImGui::GetContentRegionAvail().y - buttonsHeight;
   if (_source)
   {
      drawCharacters(editor, bodyHeight);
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

// --- the other character --------------------------------------------------------------------

void CopyAnimationsDialog::loadSource(const std::filesystem::path& path)
{
   auto project = Project::open(path);
   if (!project)
   {
      _message = "Could not open " + path.filename().string() + ": " + project.error();
      return;
   }
   if (project->spine.animations.empty())
   {
      _message = path.filename().string() + " has no animations to copy.";
      return;
   }
   _source = std::move(*project);
   _sourceName = path.filename().string();
   _isChosen.assign(_source->spine.animations.size(), 1);
   _previewed = 0;
   _shownSeconds = 0;
   _isPlaying = true;
   _pickedBone.reset();
   _mapping = {};
   _mirrorChoice.reset();
   _isMappingStale = true;
   _sourceView.isStale = true;
}

void CopyAnimationsDialog::matchIfNeeded(Editor& editor)
{
   if (!_source || !_isMappingStale)
   {
      return;
   }
   const BoneMapping previous = _mapping;
   _mapping = matchBones(_source->spine.rig, editor.rig(), _mirrorChoice);
   // Bones fixed by hand stay fixed when the matching runs again.
   const bool isSameCharacter = previous.sourceOf.size() == _mapping.sourceOf.size();
   for (size_t i = 0; isSameCharacter && (i < previous.reasons.size()); ++i)
   {
      if (previous.reasons[i] == BoneMatchReason::Picked)
      {
         _mapping.pick(static_cast<int>(i), previous.sourceOf[i]);
      }
   }
   _isMappingStale = false;
   _isResultStale = true;
   _message = std::to_string(_mapping.matchedCount()) + " of " + std::to_string(editor.rig().bones.size()) +
              " bones of this character found their match in " + _sourceName + ".";
}

void CopyAnimationsDialog::transferIfNeeded(Editor& editor)
{
   if (!_source || !_isResultStale)
   {
      return;
   }
   _result = retargetAnimations(_source->spine.rig, chosenAnimations(), editor.rig(), _mapping);
   _isResultStale = false;
   _targetView.isStale = true;
}

void CopyAnimationsDialog::close()
{
   _isPlaying = false;
   ImGui::CloseCurrentPopup();
}

// --- layout ---------------------------------------------------------------------------------

void CopyAnimationsDialog::drawSource()
{
   if (hasNativeFileDialog())
   {
      if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Choose a character..."))
      {
         askForFileToOpen(FileChoice::ProjectOrDrawing, [this](const std::filesystem::path& file) { loadSource(file); });
      }
   }
   else
   {
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - theme::px(buttonWidth) - ImGui::GetStyle().ItemSpacing.x);
      ImGui::InputTextWithHint("##character", "Path of a Kinetik project or Spine skeleton (.json)", _path, sizeof(_path));
      ImGui::SameLine();
      if (ImGui::Button("Open", {theme::px(buttonWidth), 0}) && (_path[0] != 0))
      {
         loadSource(utf8Path(_path));
      }
   }
   if (_source && hasNativeFileDialog())
   {
      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("%s", _sourceName.c_str());
   }
   if (!_message.empty())
   {
      ui::hint(_message.c_str());
   }
}

void CopyAnimationsDialog::drawEmptyState()
{
   ui::emptyState(
      ICON_FA_PEOPLE_ARROWS,
      "Give this character the moves of another",
      "Choose another Kinetik project or Spine skeleton. Its animations are fitted to this character's proportions and bones; "
      "you see both side by side before anything changes."
   );
}

void CopyAnimationsDialog::drawCharacters(Editor& editor, float height)
{
   advancePlayback();
   const float settings = theme::px(settingsWidth);
   const float viewsWidth = ImGui::GetContentRegionAvail().x - settings - ImGui::GetStyle().ItemSpacing.x;
   ImGui::BeginChild("views", {viewsWidth, height});
   const float notes = _result.notes.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() * notesLines;
   const float paneHeight = std::max(
      ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() - notes - ImGui::GetStyle().ItemSpacing.y,
      theme::px(minimumPaneHeight)
   );
   const float paneWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
   drawSourcePane({paneWidth, paneHeight});
   ImGui::SameLine();
   drawTargetPane(editor, {paneWidth, paneHeight});
   drawPlayback();
   drawNotes();
   ImGui::EndChild();
   ImGui::SameLine();
   ImGui::BeginChild("settings", {0, height});
   drawAnimations(editor);
   drawBones(editor);
   ImGui::EndChild();
}

// --- the two pictures -----------------------------------------------------------------------

void CopyAnimationsDialog::drawSourcePane(ImVec2 size)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("source", size);
   const bool isClicked = ImGui::IsItemClicked();
   const bool isHovered = ImGui::IsItemHovered();
   drawPaneBackground(min, size);
   const Animation* animation = previewedSource();
   if (animation == nullptr)
   {
      return;
   }
   const Rig& rig = _source->spine.rig;
   const int frame = shownFrame();
   const Pose pose = samplePose(rig, *animation, frame);
   const CellLayout cell = _source->cellOf(animation);
   if (_sourceView.isStale || (frame != _sourceView.shownFrame))
   {
      _sourceView.texture.upload(renderLarge(*_source, pose, cell, defaultSkin));
      _sourceView.shownFrame = frame;
      _sourceView.isStale = false;
   }
   const std::string caption = _sourceName + ": " + animation->name;
   const PaneView view = showInPane(_sourceView.texture, min, size, caption.c_str());
   const int picked = _pickedBone ? _mapping.sourceOf[static_cast<size_t>(*_pickedBone)] : -1;
   const int hovered = drawBoneLines(
      {rig, pose, _source->canvasView(cell), view, picked},
      isHovered,
      [&](int bone)
      {
         const bool isUsed = std::ranges::find(_mapping.sourceOf, bone) != _mapping.sourceOf.end();
         return isUsed ? theme::colors().accentHovered : theme::colors().textFaint;
      }
   );
   if (hovered < 0)
   {
      return;
   }
   ImGui::SetTooltip(
      _pickedBone ? "%s: click to let the picked bone copy it" : "%s: pick a bone on this character first",
      rig.bones[static_cast<size_t>(hovered)].name.c_str()
   );
   if (!isClicked)
   {
      return;
   }
   if (_pickedBone)
   {
      _mapping.pick(*_pickedBone, hovered);
      _pickedBone.reset();
      _isResultStale = true;
      return;
   }
   const auto user = std::ranges::find(_mapping.sourceOf, hovered);
   if (user != _mapping.sourceOf.end())
   {
      _pickedBone = static_cast<int>(user - _mapping.sourceOf.begin());
   }
}

void CopyAnimationsDialog::drawTargetPane(Editor& editor, ImVec2 size)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   ImGui::InvisibleButton("target", size);
   const bool isClicked = ImGui::IsItemClicked();
   const bool isHovered = ImGui::IsItemHovered();
   drawPaneBackground(min, size);
   const Rig& rig = editor.rig();
   const Animation* animation = previewedTransfer();
   const int frame = shownFrame();
   const Pose pose = (animation != nullptr) ? samplePose(rig, *animation, frame) : setupPose(rig);
   // The cell the copy gets: the replaced animation's, else its own or the project's.
   const auto& own = editor.project().spine.animations;
   const auto replaced = (animation != nullptr) ? std::ranges::find(own, animation->name, &Animation::name) : own.end();
   const CellLayout cell = editor.project().cellOf((replaced != own.end()) ? &*replaced : animation);
   if (_targetView.isStale || (frame != _targetView.shownFrame))
   {
      _targetView.texture.upload(renderLarge(editor.project(), pose, cell, editor.shownSkin()));
      _targetView.shownFrame = frame;
      _targetView.isStale = false;
   }
   const PaneView view = showInPane(_targetView.texture, min, size, "This character");
   const int hovered = drawBoneLines(
      {rig, pose, editor.project().canvasView(cell), view, _pickedBone.value_or(-1)},
      isHovered,
      [&](int bone)
      { return (_mapping.sourceOf[static_cast<size_t>(bone)] >= 0) ? theme::colors().accentHovered : theme::colors().warning; }
   );
   if (hovered < 0)
   {
      return;
   }
   ImGui::SetTooltip(
      "%s: click, then click the bone it should copy on the other character", rig.bones[static_cast<size_t>(hovered)].name.c_str()
   );
   if (isClicked)
   {
      _pickedBone = (_pickedBone == hovered) ? std::nullopt : std::optional<int>(hovered);
   }
}

void CopyAnimationsDialog::drawPlayback()
{
   if (ui::iconButton(_isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY, _isPlaying ? "Pause" : "Play both"))
   {
      _isPlaying = !_isPlaying;
   }
   ImGui::SameLine();
   const Animation* shown = previewedSource();
   ImGui::SetNextItemWidth(theme::px(previewComboWidth));
   if (ImGui::BeginCombo("##previewed", (shown != nullptr) ? shown->name.c_str() : "Tick an animation"))
   {
      const auto& animations = _source->spine.animations;
      for (size_t i = 0; i < animations.size(); ++i)
      {
         if ((_isChosen[i] != 0) && ImGui::Selectable(animations[i].name.c_str(), static_cast<int>(i) == _previewed))
         {
            _previewed = static_cast<int>(i);
            _shownSeconds = 0;
            _sourceView.isStale = true;
            _targetView.isStale = true;
         }
      }
      ImGui::EndCombo();
   }
   ui::tooltip("The animation both characters play");
   if (shown != nullptr)
   {
      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("frame %d of %d", shownFrame() + 1, shown->frameCount);
   }
}

void CopyAnimationsDialog::drawNotes()
{
   if (_result.notes.empty())
   {
      return;
   }
   ImGui::BeginChild("notes");
   for (const std::string& note : _result.notes)
   {
      ui::hint(note.c_str());
   }
   ImGui::EndChild();
}

// --- settings -------------------------------------------------------------------------------

void CopyAnimationsDialog::drawAnimations(Editor& editor)
{
   if (!ui::section("Animations"))
   {
      return;
   }
   const auto& animations = _source->spine.animations;
   const auto& own = editor.project().spine.animations;
   // A long list scrolls on its own, so the bones stay in sight below it.
   const float rows = static_cast<float>(std::min(animations.size(), maxAnimationRows));
   ImGui::BeginChild("animations", {0, rows * ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y});
   for (size_t i = 0; i < animations.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      bool isChosen = _isChosen[i] != 0;
      if (ImGui::Checkbox(animations[i].name.c_str(), &isChosen))
      {
         _isChosen[i] = isChosen ? 1 : 0;
         _isResultStale = true;
         if (isChosen || (previewedSource() == nullptr))
         {
            const auto firstChosen = std::ranges::find(_isChosen, 1);
            _previewed = isChosen ? static_cast<int>(i) : static_cast<int>(firstChosen - _isChosen.begin());
            _sourceView.isStale = true;
         }
      }
      if (std::ranges::find(own, animations[i].name, &Animation::name) != own.end())
      {
         ImGui::SameLine();
         ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().warning);
         ImGui::TextUnformatted("replaces yours");
         ImGui::PopStyleColor();
         ui::tooltip("This character has an animation of this name; copying replaces it (Undo brings it back).");
      }
      ImGui::PopID();
   }
   ImGui::EndChild();
   guide_marks::item("copy:list");
}

void CopyAnimationsDialog::drawBones(Editor& editor)
{
   if (!ui::section("Bones"))
   {
      return;
   }
   ui::hint(
      "Each bone of this character copies the bone chosen here. Fix one by clicking it on this character, then its match on "
      "the other."
   );
   bool isMirrored = _mapping.isMirrored;
   if (ImGui::Checkbox("Mirror the motions", &isMirrored))
   {
      _mirrorChoice = isMirrored;
      _isMappingStale = true;
   }
   ui::tooltip(
      "For a character drawn facing the other way: turns, steps and knee bends go the other way, and each limb copies the one "
      "drawn in its place. Found from the drawings; change it if the preview walks the wrong way."
   );
   if (!ui::beginProperties("bones", labelWidth))
   {
      return;
   }
   const Rig& rig = editor.rig();
   const std::string choices = boneChoices(_source->spine.rig, noMatch);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const bool isMatched = _mapping.sourceOf[i] >= 0;
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      const std::string label = isMatched ? rig.bones[i].name : (ICON_FA_TRIANGLE_EXCLAMATION " " + rig.bones[i].name);
      ImGui::PushStyleColor(ImGuiCol_Text, isMatched ? theme::colors().textDim : theme::colors().warning);
      ImGui::TextUnformatted(label.c_str());
      ImGui::PopStyleColor();
      ui::tooltip(reasonText(_mapping.reasons[i]));
      if (ImGui::IsItemClicked())
      {
         _pickedBone = bone;
      }
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::PushID(bone);
      int choice = _mapping.sourceOf[i] + 1;
      const bool isPicked = _pickedBone == bone;
      if (isPicked)
      {
         ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::colors().accentSoft);
      }
      if (ImGui::Combo("##source", &choice, choices.c_str()))
      {
         _mapping.pick(bone, choice - 1);
         _pickedBone.reset();
         _isResultStale = true;
      }
      if (isPicked)
      {
         ImGui::PopStyleColor();
      }
      ImGui::PopID();
   }
   ui::endProperties();
}

void CopyAnimationsDialog::drawButtons(Editor& editor)
{
   ImGui::Separator();
   ImGui::Spacing();
   const float width = theme::px(buttonWidth);
   const float apply = theme::px(applyWidth);
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width - apply - ImGui::GetStyle().ItemSpacing.x);
   if (ImGui::Button("Cancel", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      close();
      return;
   }
   ImGui::SameLine();
   // Without ticked animations there is nothing to copy: the button stays away instead of looking dim.
   if (_result.animations.empty())
   {
      return;
   }
   const bool isApplied = ui::primaryButton("Copy animations", {apply, 0});
   guide_marks::item("copy:apply");
   if (isApplied)
   {
      this->apply(editor);
      close();
   }
}

// --- behaviour ------------------------------------------------------------------------------

void CopyAnimationsDialog::advancePlayback()
{
   if (!_isPlaying)
   {
      return;
   }
   _shownSeconds += ImGui::GetIO().DeltaTime;
}

void CopyAnimationsDialog::apply(Editor& editor)
{
   transferIfNeeded(editor);
   const std::string first = _result.animations.front().name;
   const size_t count = _result.animations.size();
   RetargetResult result = _result;
   editor.project().adoptSounds(*_source, result.newEvents);
   editor.edit("copy animations", [&] { applyRetarget(editor.project().spine.rig, editor.project().spine.animations, std::move(result)); });
   const auto& animations = editor.project().spine.animations;
   const auto copied = std::ranges::find(animations, first, &Animation::name);
   editor.selectAnimation(static_cast<int>(copied - animations.begin()));
   editor.showStatus("Copied " + std::to_string(count) + " animations from " + _sourceName);
}

std::vector<Animation> CopyAnimationsDialog::chosenAnimations() const
{
   std::vector<Animation> chosen;
   for (size_t i = 0; i < _source->spine.animations.size(); ++i)
   {
      if (_isChosen[i] != 0)
      {
         chosen.push_back(_source->spine.animations[i]);
      }
   }
   return chosen;
}

const Animation* CopyAnimationsDialog::previewedSource() const
{
   const auto& animations = _source->spine.animations;
   const bool isValid = (_previewed >= 0) && (_previewed < static_cast<int>(animations.size()));
   return (isValid && (_isChosen[static_cast<size_t>(_previewed)] != 0)) ? &animations[static_cast<size_t>(_previewed)] : nullptr;
}

const Animation* CopyAnimationsDialog::previewedTransfer() const
{
   const Animation* source = previewedSource();
   if (source == nullptr)
   {
      return nullptr;
   }
   const auto found = std::ranges::find(_result.animations, source->name, &Animation::name);
   return (found != _result.animations.end()) ? &*found : nullptr;
}

int CopyAnimationsDialog::shownFrame() const
{
   const Animation* animation = previewedSource();
   if ((animation == nullptr) || (animation->frameCount <= 0))
   {
      return 0;
   }
   const auto frame = static_cast<long long>(std::floor(_shownSeconds * millisecondsPerSecond / animation->frameMilliseconds));
   return static_cast<int>(frame % animation->frameCount);
}
