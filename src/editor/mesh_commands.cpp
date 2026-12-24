#include <algorithm>

#include "core/mesh_binding.h"
#include "core/mesh_edits.h"
#include "core/mesh_weights.h"
#include "editor/editor.h"

// Meshes in Rig mode (making a part bend, its weights) and pushed mesh points while animating.

RegionAttachment* Editor::pickedPicture()
{
   if (!hasProject() || (_selectedPart < 0))
   {
      return nullptr;
   }
   const AttachmentName& name = pose().attachments[_selectedPart];
   if (!name)
   {
      return nullptr;
   }
   Rig& rig = _project->spine.rig;
   RegionAttachment* picture = shownAttachment(rig, _selectedPart, *name, shownSkin());
   if ((picture != nullptr) && picture->link)
   {
      const std::optional<int> owner = rig.findSkin(picture->link->skin);
      return owner ? shownAttachment(rig, _selectedPart, picture->link->parent, *owner) : nullptr;
   }
   return picture;
}

bool Editor::canPickedPartBend()
{
   const RegionAttachment* picture = pickedPicture();
   const Image* image = (picture != nullptr) ? _project->image(picture->imageName()) : nullptr;
   return _isRigMode && (image != nullptr) && !image->isEmpty();
}

void Editor::makePickedPartBend()
{
   RegionAttachment* picture = pickedPicture();
   if (!canPickedPartBend())
   {
      return;
   }
   const bool wasMesh = picture->mesh.has_value();
   const int slot = _selectedPart;
   editRig(wasMesh ? "change mesh detail" : "make part bend", [&] { makeBendable(*_project, slot, *picture, meshSettings.detail); });
   if (!wasMesh)
   {
      showStatus(rig().slots[slot].name + " bends now: pose its bones to see it, or paint its weights in the Bend section");
   }
}

void Editor::makePickedPartRigid()
{
   RegionAttachment* picture = pickedPicture();
   if ((picture == nullptr) || !picture->mesh)
   {
      return;
   }
   const int slot = _selectedPart;
   editRig("make part rigid", [&] { makeRigid(*_project, slot, *picture); });
}

void Editor::autoWeightPickedPart()
{
   const int slot = _selectedPart;
   editRig("auto weights", [&] { changePickedMesh([&](Mesh& mesh) { autoWeights(rig(), slot, mesh); }); });
}

void Editor::bindBoneToPickedMesh(int bone)
{
   editRig("add mesh bone", [&] { changePickedMesh([&](Mesh& mesh) { bindBone(rig(), mesh, bone); }); });
   meshSettings.brushBone = bone;  // a bone is added to be weighted next
}

void Editor::unbindBoneFromPickedMesh(int bone)
{
   const RegionAttachment* picture = pickedPicture();
   if ((picture == nullptr) || !picture->mesh || (boundBones(*picture->mesh).size() <= 1))
   {
      showStatus("A bending part follows at least one bone");
      return;
   }
   editRig("remove mesh bone", [&] { changePickedMesh([&](Mesh& mesh) { unbindBone(rig(), mesh, bone); }); });
}

void Editor::setWeightOnPickedMesh(const std::vector<int>& points, int bone, double weight)
{
   editRig("set weight", [&] { changePickedMesh([&](Mesh& mesh) { setWeight(rig(), mesh, points, bone, weight); }); });
}

int Editor::brushBone()
{
   const RegionAttachment* picture = pickedPicture();
   if ((picture == nullptr) || !picture->mesh)
   {
      return -1;
   }
   const std::vector<int> bound = boundBones(*picture->mesh);
   const auto isBound = [&](int bone) { return std::ranges::find(bound, bone) != bound.end(); };
   if (isBound(meshSettings.brushBone))
   {
      return meshSettings.brushBone;
   }
   const int own = rig().slots[_selectedPart].bone;
   return (isBound(own) || bound.empty()) ? own : bound.front();
}

std::vector<int> Editor::selectedMeshPoints()
{
   const RegionAttachment* picture = pickedPicture();
   if ((picture == nullptr) || !picture->mesh || (meshSettings.selectedPointsPart != _selectedPart))
   {
      return {};
   }
   std::vector<int> points = meshSettings.selectedPoints;
   std::erase_if(points, [&](int point) { return point >= picture->mesh->pointCount(); });
   return points;
}

void Editor::selectMeshPoints(std::vector<int> points)
{
   meshSettings.selectedPoints = std::move(points);
   meshSettings.selectedPointsPart = _selectedPart;
}

void Editor::changePickedMesh(const std::function<void(Mesh&)>& change)
{
   RegionAttachment* picture = pickedPicture();
   if ((picture == nullptr) || !picture->mesh)
   {
      return;
   }
   const Mesh before = *picture->mesh;
   change(*picture->mesh);
   carryDeformKeys(*_project, _selectedPart, picture->name, before, *picture->mesh);
   syncLinkedMeshes(_project->spine.rig);
   documentChanged();
}

void Editor::pushMeshPoints(const DeformTarget& target, const VertexOffsets& offsets)
{
   Animation* a = animation();
   if (a == nullptr)
   {
      return;
   }
   if (!isAutoKeyOn)
   {
      Pose changed = pose();
      changed.deforms[target] = offsets;
      _pendingPose = std::move(changed);
      invalidateCurrentFrame();
      return;
   }
   setKeyHoldingBefore(a->deforms[target], _frame, offsets, VertexOffsets{});
   documentChanged();
}

void Editor::registerMeshCommands()
{
   auto inRigMode = [this] { return _isRigMode; };
   auto canBend = [this] { return canPickedPartBend(); };
   auto hasMesh = [this]
   {
      const RegionAttachment* picture = _isRigMode ? pickedPicture() : nullptr;
      return (picture != nullptr) && picture->mesh.has_value();
   };
   addCommand(
      "Mesh tool (move, add and remove the points a part bends at)",
      "M",
      ImGuiKey_M,
      [this] { rigTool = RigTool::MeshPoints; },
      inRigMode,
      CommandContext::RigMode
   );
   addCommand(
      "Weight brush (paint how the points follow a bone)",
      "Shift+W",
      ImGuiMod_Shift | ImGuiKey_W,
      [this] { rigTool = RigTool::Weights; },
      inRigMode,
      CommandContext::RigMode
   );
   addCommand("Make the selected part bend (mesh and weights)", "", 0, [this] { makePickedPartBend(); }, canBend, CommandContext::RigMode);
   addCommand("Weight the selected part to its bones again", "", 0, [this] { autoWeightPickedPart(); }, hasMesh, CommandContext::RigMode);
   addCommand("Make the selected part a plain picture again", "", 0, [this] { makePickedPartRigid(); }, hasMesh, CommandContext::RigMode);
}
