#include <algorithm>

#include "core/masks.h"
#include "core/mesh_binding.h"
#include "editor/editor.h"

// Mask edits and their commands. They change the rig, in Rig mode and while animating.

namespace
{
ClippingAttachment* findMask(Rig& rig, int slot, const std::string& name)
{
   if ((slot < 0) || (slot >= static_cast<int>(rig.slots.size())))
   {
      return nullptr;
   }
   auto& masks = rig.slots[slot].clippings;
   const auto mask = std::ranges::find(masks, name, &ClippingAttachment::name);
   return (mask == masks.end()) ? nullptr : &*mask;
}
}  // namespace

void Editor::editSlots(const std::string& label, const std::function<void()>& change)
{
   const std::string picked = (_selectedPart >= 0) ? rig().slots[_selectedPart].name : std::string();
   const std::string path = (_selectedPathSlot >= 0) ? rig().slots[_selectedPathSlot].name : std::string();
   editRig(label, change);
   _selectedPart = picked.empty() ? -1 : rig().findSlot(picked);
   _selectedPathSlot = path.empty() ? -1 : rig().findSlot(path);
}

int Editor::addMaskToBone(int bone)
{
   int slot = -1;
   editSlots("add mask", [&] { slot = addMask(*_project, bone); });
   view.showMasks = true;
   showStatus("Mask added: only what is inside it shows. Drag its corners on the stage, double-click an edge for one more corner");
   return slot;
}

void Editor::removeMask(int slot, const std::string& name)
{
   editSlots("delete mask", [&] { ::removeMask(*_project, slot, name); });
}

bool Editor::renameMask(int slot, const std::string& name, const std::string& newName)
{
   Project renamed = *_project;
   if (!::renameMask(renamed, slot, name, newName))
   {
      showStatus("The name " + newName + " is taken");
      return false;
   }
   editSlots("rename mask", [&] { ::renameMask(*_project, slot, name, newName); });
   return true;
}

int Editor::setMaskedParts(int slot, const std::string& name, int first, int last)
{
   int moved = slot;
   editSlots("choose masked parts", [&] { moved = ::setMaskedParts(*_project, slot, name, first, last); });
   return moved;
}

void Editor::setMaskCorners(int slot, const std::string& name, const std::vector<Vec2>& corners)
{
   ClippingAttachment* mask = findMask(_project->spine.rig, slot, name);
   if ((mask == nullptr) || (corners.size() < minimumOutlineCorners))
   {
      return;
   }
   beginEdit("change mask outline");
   const int bone = rig().slots[slot].bone;
   const Affine toBone = setupWorld(rig()).bones[bone].inverse();
   mask->points.clear();
   for (const Vec2& corner : corners)
   {
      mask->points.push_back({{bone, toBone.apply(corner), 1.0}});
   }
   documentChanged();
}

void Editor::moveMaskCorner(int slot, const std::string& name, int corner, Vec2 to)
{
   ClippingAttachment* mask = findMask(_project->spine.rig, slot, name);
   if ((mask != nullptr) && (corner < static_cast<int>(mask->points.size())))
   {
      ::moveMaskCorner(*mask, solveWorld(rig(), shownPose(), shownSkin()), corner, to);
      documentChanged();
   }
}

void Editor::insertMaskCorner(int slot, const std::string& name, int cornerBefore, Vec2 at)
{
   if (ClippingAttachment* mask = findMask(_project->spine.rig, slot, name))
   {
      ::insertMaskCorner(*mask, solveWorld(rig(), shownPose(), shownSkin()), cornerBefore, at);
      documentChanged();
   }
}

void Editor::removeMaskCorner(int slot, const std::string& name, int corner)
{
   if (ClippingAttachment* mask = findMask(_project->spine.rig, slot, name))
   {
      mask->points.erase(mask->points.begin() + corner);
      documentChanged();
   }
}

void Editor::registerMaskCommands()
{
   addCommand(
      "Add a mask to the selected bone",
      "",
      0,
      [this] { addMaskToBone(_selectedBone); },
      [this] { return hasProject() && (_selectedBone >= 0); }
   );
   addCommand("Toggle masks", "", 0, [this] { view.showMasks = !view.showMasks; }, [] { return true; });
}
