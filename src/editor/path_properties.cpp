#include "editor/path_properties.h"

#include <array>

#include <IconsFontAwesome6.h>

#include "core/path_edits.h"
#include "editor/editor.h"
#include "editor/widgets.h"

namespace
{
constexpr float labelWidth = 84.0f;
constexpr float percent = 100.0f;
constexpr float maxSpacingPixels = 200.0f;
constexpr float pixelDragSpeed = 1.0f;
constexpr float maxProportionalSpacing = 2.0f;

constexpr std::array<const char*, 3> rotateModeLabels{"Turn along the curve", "Point at the next bone", "Stretch to the next bone"};
constexpr std::array<const char*, 4> spacingModeLabels{"Bone length + gap", "Fixed gap", "Share of the path", "Fill the whole path"};
constexpr std::array<const char*, 2> positionModeLabels{"Distance (pixels)", "Share of the path"};

// A slider for a share (0..1) shown in percent.
bool percentSlider(const char* id, double& value, const char* format)
{
   float shown = static_cast<float>(value * percent);
   ImGui::SetNextItemWidth(-FLT_MIN);
   const bool isChanged = ImGui::SliderFloat(id, &shown, 0.0f, percent, format);
   if (isChanged)
   {
      value = shown / percent;
   }
   return isChanged;
}

bool pixelDrag(const char* id, double& value, float max)
{
   float shown = static_cast<float>(value);
   ImGui::SetNextItemWidth(-FLT_MIN);
   const bool isChanged = ImGui::DragFloat(id, &shown, pixelDragSpeed, -max, max, "%.0f px");
   if (isChanged)
   {
      value = shown;
   }
   return isChanged;
}

template <typename Mode, size_t count>
bool modeCombo(const char* id, Mode& mode, const std::array<const char*, count>& labels)
{
   int selected = static_cast<int>(mode);
   ImGui::SetNextItemWidth(-FLT_MIN);
   const bool isChanged = ImGui::Combo(id, &selected, labels.data(), static_cast<int>(count));
   if (isChanged)
   {
      mode = static_cast<Mode>(selected);
   }
   return isChanged;
}
}  // namespace

void PathProperties::draw(Editor& editor)
{
   const Rig& rig = editor.rig();
   // A bone on no path gets no path settings: at most the action that puts it on one, in Rig mode.
   const bool isOnNoPath = (editor.selectedBone() >= 0) && (editor.selectedPathConstraint() < 0);
   if (pathSlots(rig).empty() || (isOnNoPath && !editor.isRigMode()) || !ui::section("Paths"))
   {
      return;
   }
   drawFollowButton(editor);
   if (rig.pathConstraints.empty() || isOnNoPath)
   {
      return;
   }
   const Pose& pose = editor.pose();
   if (ui::beginProperties("paths", labelWidth))
   {
      for (size_t i = 0; i < rig.pathConstraints.size(); ++i)
      {
         ImGui::PushID(static_cast<int>(i));
         drawPosition(editor, static_cast<int>(i), pose.paths[i]);
         ImGui::PopID();
      }
      ui::endProperties();
   }
   const int selected = (rig.pathConstraints.size() == 1) ? 0 : editor.selectedPathConstraint();
   if (selected < 0)
   {
      ui::hint("Select a bone of a tail or rope for its path settings.");
      return;
   }
   ImGui::Spacing();
   ui::heading(rig.pathConstraints[selected].name.c_str());
   if (ui::beginProperties("pathOptions", labelWidth))
   {
      drawOptions(editor, selected, pose.paths[selected]);
      drawModes(editor, selected);
      ui::endProperties();
   }
   drawChainButtons(editor, selected);
}

// In Rig mode: end the chain at the selected bone (a head on a neck stays free), or stop it.
void PathProperties::drawChainButtons(Editor& editor, int constraint)
{
   if (!editor.isRigMode())
   {
      return;
   }
   const int bone = editor.selectedBone();
   if ((bone >= 0) && canEndPathChainAt(editor.rig(), bone))
   {
      const std::string label = std::string(ICON_FA_SCISSORS "  End the chain at ") + editor.rig().bones[bone].name;
      if (ImGui::Button(label.c_str()))
      {
         editor.endPathChainAtSelectedBone();
      }
      ui::tooltip("The bones below this one stop following the path, e.g. a head at the end of a neck");
      ImGui::SameLine();
   }
   if (ImGui::Button(ICON_FA_LINK_SLASH "  Stop following the path"))
   {
      editor.stopFollowingPath(constraint);
   }
}

// In Rig mode, one click makes the tail or rope from the selected bone follow the path.
void PathProperties::drawFollowButton(Editor& editor)
{
   const int bone = editor.selectedBone();
   if (!editor.isRigMode())
   {
      return;
   }
   if (bone < 0)
   {
      ui::hint("Pick the first bone of a tail or rope to let it follow a path.");
      return;
   }
   if (editor.selectedPathConstraint() >= 0)
   {
      return;
   }
   if (ImGui::Button(ICON_FA_BEZIER_CURVE "  Follow a path"))
   {
      editor.followPathWithSelectedChain();
   }
   const std::string tip = editor.rig().bones[bone].name + " and the bones hanging below it follow the picked path";
   ui::tooltip(tip.c_str(), "Shift+F");
}

// Where the chain starts on its path: the one value most animations key, so every chain shows it.
void PathProperties::drawPosition(Editor& editor, int constraint, PathValue value)
{
   const PathConstraintData& data = editor.rig().pathConstraints[constraint];
   ui::property(data.name.c_str(), "Where the chain starts on its path. Key it to slide the chain along.");
   const bool isChanged = (data.positionMode == PathPositionMode::Percent)
                             ? percentSlider("##position", value.position, "position %.0f %%")
                             : pixelDrag("##position", value.position, maxSpacingPixels * percent);
   applyWhileDragged(editor, constraint, value, isChanged);
}

void PathProperties::drawOptions(Editor& editor, int constraint, PathValue value)
{
   const PathConstraintData& data = editor.rig().pathConstraints[constraint];
   ui::property("Spacing", "The room between the bones along the path.");
   bool isChanged = false;
   switch (data.spacingMode)
   {
      case PathSpacingMode::Length:
      case PathSpacingMode::Fixed:
         isChanged = pixelDrag("##spacing", value.spacing, maxSpacingPixels);
         break;
      case PathSpacingMode::Percent:
         isChanged = percentSlider("##spacing", value.spacing, "%.1f %%");
         break;
      case PathSpacingMode::Proportional:
      {
         float shown = static_cast<float>(value.spacing);
         ImGui::SetNextItemWidth(-FLT_MIN);
         isChanged = ImGui::SliderFloat("##spacing", &shown, 0.0f, maxProportionalSpacing, "%.2f of the path");
         value.spacing = shown;
         break;
      }
   }
   applyWhileDragged(editor, constraint, value, isChanged);

   ui::property("Follow", "How strongly the bones move onto the path (0: not at all, 100 %: fully).");
   double pull = value.mix.x;
   isChanged = percentSlider("##pull", pull, "%.0f %%");
   if (isChanged)
   {
      value.mix.x = pull;
      value.mix.y = pull;
   }
   applyWhileDragged(editor, constraint, value, isChanged);

   ui::property("Turn", "How strongly the bones turn with the path.");
   isChanged = percentSlider("##turn", value.mix.rotate, "%.0f %%");
   applyWhileDragged(editor, constraint, value, isChanged);
}

// The ways a chain sits on its path belong to the rig, not to a frame: they are never keyed.
void PathProperties::drawModes(Editor& editor, int constraint)
{
   PathConstraintData data = editor.rig().pathConstraints[constraint];
   ui::property("Bones", "How each bone turns on the path.");
   bool isChanged = modeCombo("##rotateMode", data.rotateMode, rotateModeLabels);
   ui::property("Spacing by", "What the spacing means.");
   isChanged |= modeCombo("##spacingMode", data.spacingMode, spacingModeLabels);
   ui::property("Position as", "What the position means.");
   isChanged |= modeCombo("##positionMode", data.positionMode, positionModeLabels);
   if (isChanged)
   {
      editor.edit("change path settings", [&] { editor.project().spine.rig.pathConstraints[constraint] = data; });
   }
}

void PathProperties::applyWhileDragged(Editor& editor, int constraint, const PathValue& value, bool isChanged)
{
   if (isChanged)
   {
      if (!_isDragging)
      {
         editor.beginEdit("change path");
         _isDragging = true;
      }
      editor.applyPathValue(constraint, value);
   }
   if (ImGui::IsItemDeactivated())
   {
      _isDragging = false;
   }
}
