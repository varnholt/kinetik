#include "editor/rig_panel.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "core/mesh_weights.h"
#include "core/path_edits.h"
#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* partPayload = "RIG_PART";
constexpr const char* bonePayload = "RIG_BONE";
constexpr float labelWidth = 84.0f;
constexpr float weightColumn = 0.5f;  // where the typed weights start on a bone's row
constexpr float weightDragSpeed = 0.005f;
constexpr float listShare = 0.4f;  // of the panel's free height, for the parts list
constexpr int minimumListRows = 4;

bool isOwnBone(const Rig& rig, int bone)
{
   const int slot = rig.findSlot(rig.bones[bone].name);
   return (slot >= 0) && (rig.slots[slot].bone == bone);
}

// Hands and feet are marked in the lists by their own icon.
const char* boneIcon(const Rig& rig, int bone)
{
   if (limbEndConstraint(rig, bone) >= 0)
   {
      return ICON_FA_HAND;
   }
   if (rig.transformConstraintContaining(bone) >= 0)
   {
      return ICON_FA_CLONE;  // copies another bone's movement
   }
   return isOwnBone(rig, bone) ? ICON_FA_IMAGE : ICON_FA_BONE;
}
}  // namespace

void RigPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   if (!editor.isRigMode())
   {
      drawIntro(editor);
      ImGui::End();
      return;
   }
   drawActions(editor);
   drawSelection(editor);
   drawBend(editor);
   drawPartList(editor);
   drawSkeleton(editor);
   ImGui::End();
}

void RigPanel::drawIntro(Editor& editor)
{
   ImGui::Spacing();
   ui::heading("Build your own character");
   ui::hint("Rig mode puts your drawings together: drop in the part images, place each joint, and hang the parts on each other.");
   ImGui::Spacing();
   if (ui::primaryButton(ICON_FA_PERSON_RAYS "  Start Rig mode", {ImGui::GetContentRegionAvail().x, 0}))
   {
      editor.toggleRigMode();
   }
   ui::tooltip("Works on the setup pose; your animations follow the rig", "R");
}

void RigPanel::drawActions(Editor& editor)
{
   if (ui::primaryButton(ICON_FA_IMAGES "  Add images as parts...", {ImGui::GetContentRegionAvail().x, 0}))
   {
      editor.chooseImagesToAdd();
   }
   guide_marks::item("rig:add");
   ui::tooltip("PNG images of the parts, one image per part. You can also drop them, or a folder of them, onto the stage.");
   if (ImGui::Button(ICON_FA_FILM "  Add a picture sequence...", {ImGui::GetContentRegionAvail().x, 0}))
   {
      editor.chooseSequenceImages();
   }
   ui::tooltip("Numbered PNG images, like flame_01 and flame_02, that one part plays one after the other");
   const char* leaveLabel = ICON_FA_CHECK "  Leave Rig mode";
   const float leaveWidth = ImGui::CalcTextSize(leaveLabel).x + (ImGui::GetStyle().FramePadding.x * 2);
   const float autoRigWidth = ImGui::GetContentRegionAvail().x - leaveWidth - ImGui::GetStyle().ItemSpacing.x;
   if (ImGui::Button(ICON_FA_WAND_MAGIC_SPARKLES "  Auto-rig", {autoRigWidth, 0}))
   {
      editor.openAutoRig();
   }
   ui::tooltip(
      "For one picture of the whole character, or the layers of a Photoshop or Aseprite file: suggests bones, joints, hands and feet, and "
      "cuts one picture into parts. Part images added one by one are rigged by hand."
   );
   ImGui::SameLine();
   if (ImGui::Button(leaveLabel, {leaveWidth, 0}))
   {
      editor.toggleRigMode();
   }
   ui::tooltip("Back to animating", "R");
   guide_marks::item("rig:leave");

   ImGui::Spacing();
}

// The parts front to back, as the artist thinks of layers; dragging one onto another puts it there.
void RigPanel::drawPartList(Editor& editor)
{
   if (!ui::section("Parts, front to back"))
   {
      return;
   }
   const int count = static_cast<int>(editor.rig().slots.size());
   if (count == 0)
   {
      ui::hint("No parts yet: drop PNG images onto the stage.");
      ImGui::Spacing();
      return;
   }
   const float rowHeight = ImGui::GetFrameHeight();
   const float wanted = (static_cast<float>(count) * rowHeight) + (ImGui::GetStyle().WindowPadding.y * 2);
   const float height =
      std::clamp(wanted, minimumListRows * rowHeight, std::max(minimumListRows * rowHeight, ImGui::GetContentRegionAvail().y * listShare));
   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().appBackground);
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, theme::px(1)});
   ImGui::BeginChild("parts", {0, height}, ImGuiChildFlags_Borders);
   for (int slot = count - 1; slot >= 0; --slot)
   {
      drawPartRow(editor, slot);
   }
   ImGui::EndChild();
   guide_marks::item("rig:parts");
   ImGui::PopStyleVar();
   ImGui::PopStyleColor();
   ImGui::Spacing();
}

void RigPanel::drawPartRow(Editor& editor, int slot)
{
   const Rig& rig = editor.rig();
   ImGui::PushID(slot);
   const char* icon = isPathSlot(rig, slot) ? ICON_FA_BEZIER_CURVE : boneIcon(rig, rig.slots[slot].bone);
   const std::string label = std::string(icon) + "   " + rig.slots[slot].name;
   if (ImGui::Selectable(label.c_str(), editor.selectedPart() == slot))
   {
      editor.selectPart(slot);
   }
   if (ImGui::BeginDragDropSource())
   {
      ImGui::SetDragDropPayload(partPayload, &slot, sizeof(slot));
      ImGui::TextUnformatted(rig.slots[slot].name.c_str());
      ImGui::EndDragDropSource();
   }
   if (ImGui::BeginDragDropTarget())
   {
      if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(partPayload))
      {
         const int moved = *static_cast<const int*>(payload->Data);
         const std::string name = rig.slots[moved].name;
         editor.editRig("change draw order", [&] { moveInDrawOrder(editor.project(), moved, slot); });
         editor.selectPart(editor.rig().findSlot(name));
      }
      ImGui::EndDragDropTarget();
   }
   ui::tooltip("Drag up or down to draw it in front of or behind other parts", "Page Up / Down");
   ImGui::PopID();
}

// The bones as a tree: what hangs on what. Dropping a bone onto another hangs it there.
void RigPanel::drawSkeleton(Editor& editor)
{
   if (!ui::section("Skeleton"))
   {
      return;
   }
   const Rig& rig = editor.rig();
   ImGui::BeginGroup();
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      if (rig.bones[bone].parent < 0)
      {
         drawBoneNode(editor, bone);
      }
   }
   ImGui::EndGroup();
   guide_marks::item("rig:skeleton");
   ImGui::Spacing();
}

void RigPanel::drawBoneNode(Editor& editor, int bone)
{
   const Rig& rig = editor.rig();
   std::vector<int> children;
   for (int child = 0; child < static_cast<int>(rig.bones.size()); ++child)
   {
      // IK targets are set up by the hand and foot switch and stay out of the way here.
      if ((rig.bones[child].parent == bone) && !rig.isIkTarget(child))
      {
         children.push_back(child);
      }
   }
   ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
   if (children.empty())
   {
      flags |= ImGuiTreeNodeFlags_Leaf;
   }
   if (editor.selectedBone() == bone)
   {
      flags |= ImGuiTreeNodeFlags_Selected;
   }
   const std::string label = std::string(boneIcon(rig, bone)) + "  " + rig.bones[bone].name;
   const bool isOpen = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(bone)), flags, "%s", label.c_str());
   if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
   {
      editor.selectBone(bone);
   }
   if ((rig.bones[bone].parent >= 0) && ImGui::BeginDragDropSource())
   {
      ImGui::SetDragDropPayload(bonePayload, &bone, sizeof(bone));
      ImGui::Text("Hang %s on...", rig.bones[bone].name.c_str());
      ImGui::EndDragDropSource();
   }
   if (ImGui::BeginDragDropTarget())
   {
      if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(bonePayload))
      {
         attach(editor, *static_cast<const int*>(payload->Data), bone);
      }
      ImGui::EndDragDropTarget();
   }
   if (isOpen)
   {
      for (int child : children)
      {
         drawBoneNode(editor, child);
      }
      ImGui::TreePop();
   }
}

void RigPanel::attach(Editor& editor, int bone, int parent)
{
   const Rig& rig = editor.rig();
   const std::string name = rig.bones[bone].name;
   const std::string parentName = rig.bones[parent].name;
   if ((bone == parent) || rig.isDescendant(parent, bone))
   {
      editor.showStatus(name + " cannot hang on " + parentName + ", which hangs on it");
      return;
   }
   editor.editRig("attach " + name, [&] { setParent(editor.project(), bone, parent); });
   editor.selectBone(editor.rig().findBone(name));
   editor.showStatus(name + " hangs on " + parentName + " now");
}

void RigPanel::drawSelection(Editor& editor)
{
   const int bone = editor.selectedBone();
   const Rig& rig = editor.rig();
   if ((bone < 0) || (bone >= static_cast<int>(rig.bones.size())))
   {
      ui::hint("Click a part on the stage or in a list to name it, hang it on another part, or make it a hand or foot.");
      ImGui::Spacing();
      return;
   }
   const std::string title = std::string("Selected  ") + rig.bones[bone].name + "###selected";
   if (!ui::section(title.c_str()))
   {
      return;
   }
   if (ui::beginProperties("rig selection", labelWidth))
   {
      drawNameField(editor, bone);
      drawParentChoice(editor, bone);
      if (rig.bones[bone].parent < 0)
      {
         drawRootPosition(editor, bone);
      }
      ui::endProperties();
   }
   if (rig.bones[bone].parent < 0)
   {
      ui::hint("Everything hangs on the root. Drag its cross on the stage, or type its place here; the character stays where it is.");
      ImGui::Spacing();
      return;
   }
   drawLimbSwitch(editor, bone);
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_TRASH "  Delete"))
   {
      editor.runCommand("Delete the selected part or bone");
   }
   ui::tooltip("Delete it; what hangs on it stays in place", "Delete");
   ImGui::Spacing();
   ui::hint("Drag the round dot to the joint it turns around, and the end of the bone to where the next part starts.");
}

void RigPanel::drawNameField(Editor& editor, int bone)
{
   const std::string& current = editor.rig().bones[bone].name;
   if (_nameOf != current)
   {
      _name = current;
      _nameOf = current;
   }
   ui::property("Name");
   ImGui::SetNextItemWidth(-1);
   if (_isRenameRequested)
   {
      ImGui::SetKeyboardFocusHere();
      _isRenameRequested = false;
   }
   ui::inputText("##name", _name);
   if (!ImGui::IsItemDeactivatedAfterEdit() || (_name == current))
   {
      return;
   }
   const std::string wanted = _name;
   const int part = editor.selectedPart();
   const Rig& rig = editor.rig();
   const bool isTaken = ((rig.findBone(wanted) >= 0) && (rig.findBone(wanted) != bone)) ||
                        ((part >= 0) && (rig.findSlot(wanted) >= 0) && (rig.findSlot(wanted) != part));
   if (wanted.empty() || isTaken)
   {
      _name = current;
      editor.showStatus(wanted.empty() ? std::string("A name cannot be empty") : "The name " + wanted + " is taken");
      return;
   }
   editor.editRig(
      "rename " + current,
      [&]
      {
         Rig& edited = editor.project().spine.rig;
         if (part >= 0)
         {
            renamePart(edited, part, wanted);
         }
         else
         {
            renameBone(edited, bone, wanted);
         }
      }
   );
}

void RigPanel::drawParentChoice(Editor& editor, int bone)
{
   const Rig& rig = editor.rig();
   const int parent = rig.bones[bone].parent;
   if (parent < 0)
   {
      return;
   }
   ui::property("Hangs on", "The part or bone it moves with");
   ImGui::SetNextItemWidth(-1);
   const bool isOpen = ImGui::BeginCombo("##parent", rig.bones[parent].name.c_str());
   if (!isOpen)
   {
      guide_marks::item("rig:hangs on");
      return;
   }
   for (int candidate = 0; candidate < static_cast<int>(rig.bones.size()); ++candidate)
   {
      if (rig.isDescendant(candidate, bone) || rig.isIkTarget(candidate))
      {
         continue;
      }
      const std::string label = std::string(boneIcon(rig, candidate)) + "  " + rig.bones[candidate].name;
      if (ImGui::Selectable(label.c_str(), candidate == parent) && (candidate != parent))
      {
         attach(editor, bone, candidate);
         break;
      }
   }
   ImGui::EndCombo();
}

// Where the root is, in art pixels from the stage's zero point. One undo step per drag or typed value.
void RigPanel::drawRootPosition(Editor& editor, int root)
{
   const Vec2 current = setupWorldWithoutIk(editor.rig()).origin(root);
   float position[2] = {static_cast<float>(current.x), static_cast<float>(current.y)};
   ui::property("Position", "Art pixels from the point the game places the character by; 0, 0 puts the root back on it");
   ImGui::SetNextItemWidth(-1);
   const bool isMoved = ImGui::DragFloat2("##root position", position, 1.0f, 0, 0, "%.0f");
   guide_marks::item("rig:position");
   if (isMoved)
   {
      if (!_isRootHeld)
      {
         editor.beginEdit("move root");
         _isRootHeld = true;
      }
      Rig& rig = editor.project().spine.rig;
      editor.changeRig([&] { movePivot(rig, root, {position[0], position[1]}); });
   }
   if (!ImGui::IsItemActive())
   {
      _isRootHeld = false;
   }
}

void RigPanel::drawLimbSwitch(Editor& editor, int bone)
{
   const Rig& rig = editor.rig();
   const bool isLimbEnd = limbEndConstraint(rig, bone) >= 0;
   const bool isPossible = isLimbEnd || canBeLimbEnd(rig, bone);
   ImGui::BeginDisabled(!isPossible);
   if (isLimbEnd)
   {
      ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accentSoft);
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().accentHovered);
   }
   if (ImGui::Button(isLimbEnd ? ICON_FA_CHECK "  Hand or foot" : ICON_FA_HAND "  Hand or foot"))
   {
      editor.runCommand("Hand or foot: set up IK for the selected part");
   }
   guide_marks::item("rig:hand or foot");
   if (isLimbEnd)
   {
      ImGui::PopStyleColor(2);
   }
   ImGui::EndDisabled();
   if (isLimbEnd)
   {
      ui::tooltip("It is a hand or foot: in posing, drag its orange ring and the two parts above bend to follow. Click to undo that.", "H");
   }
   else if (isPossible)
   {
      ui::tooltip("Make it a hand or foot: the two parts above it (arm or leg) follow it with IK when you pose", "H");
   }
   else
   {
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      {
         ImGui::SetTooltip("A hand or foot hangs below two parts, like hand > forearm > upper arm. Hang those on each other first.");
      }
   }
}

// Whether the picked part bends: one button cuts it into a mesh weighted to the bones near it;
// then the detail, the weights again, the mesh and weight tools, or back to a plain picture.
void RigPanel::drawBend(Editor& editor)
{
   if ((editor.selectedPart() < 0) || !editor.canPickedPartBend() || !ui::section("Bend"))
   {
      return;
   }
   const RegionAttachment* picture = editor.pickedPicture();
   const bool isMesh = picture->mesh.has_value();
   if (!isMesh)
   {
      ui::hint("A plain picture turns with its bone. Make it bend to stretch it over several bones, like a sleeve over an elbow.");
      ImGui::Spacing();
      if (ui::primaryButton(ICON_FA_WAND_MAGIC_SPARKLES "  Make it bend", {ImGui::GetContentRegionAvail().x, 0}))
      {
         editor.makePickedPartBend();
      }
      ui::tooltip("Cuts the picture into triangles and weights them to the bones near it");
      ImGui::Spacing();
      return;
   }
   drawDetail(editor, *picture->mesh);
   drawMeshBones(editor, *picture->mesh);
   const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
   if (ImGui::Button(ICON_FA_ROTATE "  Auto weights", {half, 0}))
   {
      editor.autoWeightPickedPart();
   }
   ui::tooltip("Weights the points to the bones near them again, smoothly across the joints");
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_IMAGE "  Plain picture", {half, 0}))
   {
      editor.makePickedPartRigid();
   }
   ui::tooltip("Stops it bending; its pushed points in animations go too");
   drawMeshTools(editor);
   ImGui::Spacing();
}

// The detail this mesh was cut at. A mesh with points placed by hand (or from a file) has none:
// cutting it again would replace those points, so the slider asks first.
void RigPanel::drawDetail(Editor& editor, const Mesh& mesh)
{
   MeshSettings& settings = editor.meshSettings;
   const bool isCut = mesh.detail.has_value();
   if (isCut && !_isDetailHeld)
   {
      settings.detail = static_cast<float>(*mesh.detail);
   }
   if (ui::beginProperties("bend", labelWidth))
   {
      ui::property(
         "Detail",
         isCut ? "Fewer, bigger triangles to the left; more points to bend at to the right"
               : "Its points were placed by hand or came from a file. Changing the detail cuts the mesh again, and asks first."
      );
      ImGui::SetNextItemWidth(-1);
      ImGui::SliderFloat("##detail", &settings.detail, 0.0f, 1.0f, (isCut || _isDetailHeld) ? "%.2f" : "hand-placed points");
      _isDetailHeld = ImGui::IsItemActive();
      if (ImGui::IsItemDeactivatedAfterEdit())
      {
         if (isCut)
         {
            editor.makePickedPartBend();
         }
         else
         {
            _isCutAgainAsked = true;
         }
      }
      ui::endProperties();
   }
   drawCutAgainQuestion(editor);
}

void RigPanel::drawCutAgainQuestion(Editor& editor)
{
   constexpr const char* popupName = "Cut the mesh again?";
   if (_isCutAgainAsked)
   {
      ImGui::OpenPopup(popupName);
      _isCutAgainAsked = false;
   }
   if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
   {
      return;
   }
   ImGui::Text("Cut this mesh again at detail %.2f?", editor.meshSettings.detail);
   ui::hint("Its points were placed by hand or came from a file. Cutting it again replaces them; Undo brings them back.");
   ImGui::Spacing();
   if (ui::primaryButton("Cut again"))
   {
      editor.makePickedPartBend();
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ImGui::Button("Keep my points") || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

// The bones the mesh follows, each with its share of the selected points, which can be typed.
void RigPanel::drawMeshBones(Editor& editor, const Mesh& mesh)
{
   const Rig& rig = editor.rig();
   const std::vector<int> bound = boundBones(mesh);
   const std::vector<int> points = editor.selectedMeshPoints();
   const std::string heading =
      points.empty() ? std::string("Bones") : ("Bones: weights of " + std::to_string(points.size()) + " selected points");
   ui::heading(heading.c_str());
   const float removeWidth = ImGui::GetFrameHeight();
   for (int bone : bound)
   {
      ImGui::PushID(bone);
      const std::string label = std::string(boneIcon(rig, bone)) + "  " + rig.bones[bone].name;
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(label.c_str());
      if (!points.empty())
      {
         drawTypedWeight(editor, mesh, points, bone, removeWidth);
      }
      ImGui::SameLine(ImGui::GetContentRegionMax().x - removeWidth);
      if (ui::iconButton(ICON_FA_XMARK, "Stop following this bone: its share goes to the mesh's other bones", nullptr, bound.size() > 1))
      {
         editor.unbindBoneFromPickedMesh(bone);
      }
      ImGui::PopID();
   }
   drawAddMeshBone(editor, bound);
   if (points.empty())
   {
      ui::hint("To type weights, pick points with Edit points: click one, Shift+click more.");
   }
   ImGui::Spacing();
}

// The average weight of `bone` on the selected points; dragging or typing sets it on all of them.
void RigPanel::drawTypedWeight(Editor& editor, const Mesh& mesh, const std::vector<int>& points, int bone, float rightSpace)
{
   ImGui::SameLine(ImGui::GetContentRegionMax().x * weightColumn);
   ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - rightSpace - ImGui::GetStyle().ItemSpacing.x);
   const std::vector<double> weights = weightsOf(mesh, bone);
   double total = 0;
   for (int point : points)
   {
      total += weights[point];
   }
   float weight = static_cast<float>(total / static_cast<double>(points.size()));
   const bool isChanged = ImGui::DragFloat("##weight", &weight, weightDragSpeed, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
   if (ImGui::IsItemActivated())
   {
      editor.beginEdit("set weight");
   }
   if (isChanged)
   {
      editor.changePickedMesh([&](Mesh& changed) { setWeight(editor.rig(), changed, points, bone, weight); });
   }
   ui::tooltip("How strongly the selected points follow this bone (their average). Drag, or double-click to type it.");
}

void RigPanel::drawAddMeshBone(Editor& editor, const std::vector<int>& bound)
{
   const Rig& rig = editor.rig();
   ImGui::SetNextItemWidth(-1);
   const bool isOpen = ImGui::BeginCombo("##add bone", ICON_FA_PLUS "  Add a bone to follow", ImGuiComboFlags_HeightLarge);
   ui::tooltip("The mesh can follow this bone too; its weight starts at 0, then paint or type it");
   if (!isOpen)
   {
      return;
   }
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      const bool isBound = std::ranges::find(bound, bone) != bound.end();
      if (isBound || rig.isIkTarget(bone) || (rig.bones[bone].parent < 0))
      {
         continue;
      }
      const std::string label = std::string(boneIcon(rig, bone)) + "  " + rig.bones[bone].name;
      if (ImGui::Selectable(label.c_str()))
      {
         editor.bindBoneToPickedMesh(bone);
      }
   }
   ImGui::EndCombo();
}

// The stage tools for a bending part, picked here as well as in the toolbar.
void RigPanel::drawMeshTools(Editor& editor)
{
   static constexpr std::array<ui::Segment, 2> tools{{
      {"Edit points", "Drag a point on the stage to move it, double-click to add one, right-click to remove one", "M"},
      {"Paint weights", "Paint how strongly the points follow a bone", "Shift+W"},
   }};
   static constexpr std::array<RigTool, 2> toolOf{RigTool::MeshPoints, RigTool::Weights};
   ImGui::Spacing();
   const auto shown = std::ranges::find(toolOf, editor.rigTool);
   int selected = (shown == toolOf.end()) ? -1 : static_cast<int>(std::distance(toolOf.begin(), shown));
   if (ui::segmented("mesh tools", &selected, tools))
   {
      editor.rigTool = toolOf[selected];
   }
   switch (editor.rigTool)
   {
      case RigTool::MeshPoints:
         ui::hint("Drag a point to move it, double-click to add one, right-click to remove one.");
         break;
      case RigTool::Weights:
         drawWeightBrush(editor);
         break;
      default:
         ui::hint("Edit the points it bends at, or paint how they follow its bones.");
         break;
   }
}

void RigPanel::drawWeightBrush(Editor& editor)
{
   MeshSettings& settings = editor.meshSettings;
   const Rig& rig = editor.rig();
   ImGui::Spacing();
   static constexpr std::array<ui::Segment, 3> brushes{{
      {"More", "The points under the brush follow the bone more"},
      {"Less", "... less, and their other bones more (or hold Shift)"},
      {"Smooth", "Blends the weights with the points around, for a softer joint"},
   }};
   int brush = static_cast<int>(settings.brush);
   if (ui::segmented("brush", &brush, brushes))
   {
      settings.brush = static_cast<WeightBrush>(brush);
   }
   if (!ui::beginProperties("brush settings", labelWidth))
   {
      return;
   }
   const int bone = editor.brushBone();
   const RegionAttachment* picture = editor.pickedPicture();
   ui::property("Bone", "The bone the brush paints, one of the mesh's bones; red points follow it fully, blue not at all");
   ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x));
   if (ImGui::BeginCombo("##brush bone", rig.bones[bone].name.c_str()))
   {
      for (int candidate : boundBones(*picture->mesh))
      {
         const std::string label = std::string(boneIcon(rig, candidate)) + "  " + rig.bones[candidate].name;
         if (ImGui::Selectable(label.c_str(), candidate == bone))
         {
            settings.brushBone = candidate;
         }
      }
      ImGui::EndCombo();
   }
   ImGui::SameLine();
   if (ui::toggleButton(ICON_FA_CROSSHAIRS, settings.isPickingBone, "Pick the bone on the stage: click near it", "Alt+click"))
   {
      settings.isPickingBone = !settings.isPickingBone;
   }
   ui::property("Size");
   ImGui::SetNextItemWidth(-1);
   ImGui::SliderFloat("##brush size", &settings.brushRadius, 5.0f, 200.0f, "%.0f px");
   ui::property("Strength");
   ImGui::SetNextItemWidth(-1);
   ImGui::SliderFloat("##brush strength", &settings.brushStrength, 0.02f, 1.0f, "%.2f");
   ui::endProperties();
}
