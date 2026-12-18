#include <string>
#include <vector>

#include "core/path_edits.h"
#include "editor/editor.h"

// Paths: keying a path constraint's values, picking a path, making a chain follow it, and the
// commands for them.

void Editor::setPathValue(int constraint, const PathValue& value)
{
   beginEdit("change path");
   applyPathValue(constraint, value);
}

void Editor::applyPathValue(int constraint, const PathValue& value)
{
   Animation* a = animation();
   if ((a != nullptr) && !isAutoKeyOn)
   {
      Pose changed = pose();
      changed.paths[constraint] = value;
      _pendingPose = std::move(changed);
      _isCurrentFrameValid = false;
      return;
   }
   if (a == nullptr)
   {
      _project->spine.rig.pathConstraints[constraint].setup = value;
      documentChanged();
      return;
   }
   PathTimelines& keys = a->paths[constraint];
   const PathValue before = pose().paths[constraint];
   const PathValue& setup = rig().pathConstraints[constraint].setup;
   if (value.position != before.position)
   {
      setKeyHoldingBefore(keys.position, _frame, value.position, setup.position);
   }
   if (value.spacing != before.spacing)
   {
      setKeyHoldingBefore(keys.spacing, _frame, value.spacing, setup.spacing);
   }
   if (value.mix != before.mix)
   {
      setKeyHoldingBefore(keys.mix, _frame, value.mix, setup.mix);
   }
   documentChanged();
}

int Editor::selectedPathConstraint() const
{
   return hasProject() ? rig().pathConstraintContaining(_selectedBone) : -1;
}

int Editor::selectedPathSlot() const
{
   const bool isPath = hasProject() && (_selectedPathSlot >= 0) && (_selectedPathSlot < static_cast<int>(rig().slots.size())) &&
                       !rig().slots[_selectedPathSlot].paths.empty();
   return isPath ? _selectedPathSlot : -1;
}

void Editor::selectPath(int slot)
{
   _selectedPathSlot = slot;
}

void Editor::followPathWithSelectedChain()
{
   const std::vector<int> paths = pathSlots(rig());
   const int path = (selectedPathSlot() >= 0) ? selectedPathSlot() : ((paths.size() == 1) ? paths.front() : -1);
   if (path < 0)
   {
      showStatus(paths.empty() ? "Draw a path first (Shift+P in Rig mode)" : "Click a point of the path the chain should follow");
      return;
   }
   if (_selectedBone < 0)
   {
      showStatus("Pick the bone where the tail or rope starts");
      return;
   }
   const std::vector<int> chain = chainFrom(rig(), _selectedBone, path);
   if (chain.empty())
   {
      showStatus("The path hangs on this bone: pick a bone that does not carry it");
      return;
   }
   editRig("follow path", [&] { followPath(*_project, chain, path); });
   const std::string followers = (chain.size() == 1) ? rig().bones[chain.front()].name
                                                     : std::to_string(chain.size()) + " bones from " + rig().bones[chain.front()].name;
   const char* verb = (chain.size() == 1) ? " now follows " : " now follow ";
   showStatus(followers + verb + rig().slots[path].name + ". Slide along it with Position in Properties.");
}

void Editor::stopFollowingPath(int constraint)
{
   const std::string name = rig().pathConstraints[constraint].name;
   editRig(
      "stop following path", [&] { removePathConstraints(*_project, [&name](const PathConstraintData& c) { return c.name == name; }); }
   );
}

void Editor::endPathChainAtSelectedBone()
{
   const int bone = _selectedBone;
   editRig("end path chain", [&] { endPathChainAt(_project->spine.rig, bone); });
   showStatus("The chain ends at " + rig().bones[bone].name + ": the bones below it hang on it again");
}

void Editor::registerPathCommands()
{
   auto canFollow = [this] { return _isRigMode && (_selectedBone >= 0) && !pathSlots(rig()).empty(); };
   auto canEndChain = [this] { return _isRigMode && (_selectedBone >= 0) && canEndPathChainAt(rig(), _selectedBone); };
   addCommand(
      "Follow path: the tail or rope from the selected bone follows a path",
      "Shift+F",
      ImGuiMod_Shift | ImGuiKey_F,
      [this] { followPathWithSelectedChain(); },
      canFollow,
      CommandContext::RigMode
   );
   addCommand(
      "End path chain: the bones below the selected bone stop following the path",
      "",
      0,
      [this] { endPathChainAtSelectedBone(); },
      canEndChain,
      CommandContext::RigMode
   );
}
