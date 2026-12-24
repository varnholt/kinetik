#include "core/transform_constraint_edits.h"
#include "editor/editor.h"

// Transform constraints: one bone copying another's rotation, position, scale and shear. Keying
// their mixes, adding and removing them, and changing their settings.

void Editor::setTransformMix(int constraint, const TransformMix& mix)
{
   beginEdit("change copied transform");
   Animation* a = animation();
   if ((a != nullptr) && !isAutoKeyOn)
   {
      Pose changed = pose();
      changed.transforms[constraint] = mix;
      _pendingPose = std::move(changed);
      invalidateCurrentFrame();
      return;
   }
   if (a == nullptr)
   {
      _project->spine.rig.transformConstraints[constraint].setup = mix;
      documentChanged();
      return;
   }
   setKeyHoldingBefore(a->transforms[constraint], _frame, mix, rig().transformConstraints[constraint].setup);
   documentChanged();
}

void Editor::setTransformConstraint(int constraint, const TransformConstraintData& data)
{
   edit("change copied transform", [&] { _project->spine.rig.transformConstraints[constraint] = data; });
}

void Editor::copyTransformToSelectedBone(int target)
{
   if (!canSelectedBoneCopy(target))
   {
      return;
   }
   const int bone = _selectedBone;
   editRig("copy " + rig().bones[target].name, [&] { addTransformConstraint(*_project, bone, target); });
}

void Editor::stopCopyingTransform(int constraint)
{
   editRig(
      "stop copying " + rig().bones[rig().transformConstraints[constraint].target].name,
      [&] { removeTransformConstraint(*_project, constraint); }
   );
}

int Editor::selectedTransformConstraint() const
{
   return hasProject() ? rig().transformConstraintContaining(_selectedBone) : -1;
}

bool Editor::canSelectedBoneCopy(int target) const
{
   const bool hasBones = hasProject() && (_selectedBone >= 0) && (target >= 0) && (target < static_cast<int>(rig().bones.size()));
   return hasBones && (target != _selectedBone) && !rig().isDescendant(target, _selectedBone) &&
          (rig().transformConstraintContaining(_selectedBone) < 0);
}
