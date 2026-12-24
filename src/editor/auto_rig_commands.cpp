// Auto-rig: the editor's side of building a first rig for a character picture.

#include <algorithm>

#include <IconsFontAwesome6.h>

#include "core/mesh_edits.h"
#include "core/mesh_generation.h"
#include "core/rig_building.h"
#include "editor/auto_rig_dialog.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"

namespace
{
constexpr const char* autoRigPictureCommand = "Auto-rig a character picture...";
constexpr const char* autoRigPartsCommand = "Auto-rig: suggest bones for the parts";

std::string describe(const AutoRigPlan& plan, const Rig& rig)
{
   const size_t limbEnds = std::ranges::count_if(plan.proposal.bones, [](const ProposedBone& b) { return b.isLimbEnd; });
   std::string text = "Auto-rigged: " + std::to_string(plan.proposal.bones.size()) + " bones";
   if (!plan.drawing.layers.empty())
   {
      text += ", " + std::to_string(plan.drawing.layers.size()) + " parts";
   }
   if (limbEnds > 0)
   {
      text += ", " + std::to_string(limbEnds) + " hands and feet with IK";
   }
   return text + " - " + std::to_string(rig.bones.size()) + " bones in the rig; fix anything in Rig mode";
}
// The whole picture becomes a mesh weighted to the suggested bones.
void makePictureBend(Project& project, const RigProposal& proposal)
{
   for (const PartOnBone& part : proposal.parts)
   {
      Rig& rig = project.spine.rig;
      const int slot = rig.findSlot(part.part);
      if ((slot >= 0) && !rig.slots[slot].attachments.empty())
      {
         makeBendable(project, slot, rig.slots[slot].attachments.front(), defaultMeshDetail);
      }
   }
}
}  // namespace

void Editor::openAutoRig(const std::filesystem::path& picture)
{
   if (!picture.empty())
   {
      _autoRigDialog->openPicture(picture);
   }
   else if (hasProject())
   {
      _autoRigDialog->openProjectParts(*this);
   }
}

void Editor::applyAutoRig(const AutoRigPlan& plan)
{
   const bool isNewProject = !plan.source.empty() && ensureProjectFor(plan.source);
   if (!hasProject())
   {
      return;
   }
   // Rigged in a copy first, so the whole change is one undo step.
   Project rigged = *_project;
   if (plan.replacedPart >= 0)
   {
      // A character of one picture is rigged afresh: its bones give way to the suggested ones.
      deletePart(rigged, plan.replacedPart);
      for (int bone = static_cast<int>(rigged.spine.rig.bones.size()) - 1; bone >= 0; --bone)
      {
         if (bone != rootBone(rigged.spine.rig))
         {
            deleteBone(rigged, bone);
         }
      }
   }
   std::string layerSource = rigged.settings.layerSource.file;
   if (plan.isLayeredFile)
   {
      layerSource = std::filesystem::proximate(plan.source, rigged.projectFile().parent_path()).generic_string();
   }
   if (plan.drawing.layers.empty())
   {
      applyProposal(rigged, plan.proposal);
   }
   else
   {
      importAndRig(rigged, plan.drawing, plan.proposal, layerSource);
   }
   if (plan.bends)
   {
      makePictureBend(rigged, plan.proposal);
   }
   editRig("auto-rig", [this, &rigged] { *_project = std::move(rigged); });
   _frameCache.clear();
   if (isNewProject)
   {
      _history.clear();  // an empty project is nothing to go back to
   }
   rememberLayerSourceTime();
   if (!_isRigMode)
   {
      toggleRigMode();
   }
   showStatus(describe(plan, rig()) + (isNewProject ? " - save to keep the new project" : ""));
}

void Editor::registerAutoRigCommands()
{
   addCommand(
      autoRigPictureCommand,
      "",
      0,
      [this]
      {
         if (!hasNativeFileDialog())
         {
            _autoRigDialog->askForPicture();
         }
         else
         {
            askForFileToOpen(FileChoice::CharacterPicture, [this](const std::filesystem::path& file) { openAutoRig(file); });
         }
      },
      [] { return true; }
   );
   addCommand(autoRigPartsCommand, "", 0, [this] { openAutoRig(); }, [this] { return hasProject(); });
   // Only for its start screen button: dropped pictures still become parts, which Rig mode's
   // Auto-rig then cuts.
   _importers.add(
      {.name = "Auto-rig a character picture",
       .import = [](Editor& editor, const std::vector<std::filesystem::path>& files) { editor.openAutoRig(files.front()); },
       .fileMenuCommand = autoRigPictureCommand,
       .startButton = ICON_FA_WAND_MAGIC_SPARKLES "  Auto-rig a character picture...",
       .startTooltip = "Drop in one picture of your character: Kinetik suggests the bones, pivots and parts, you only fix them"}
   );
}
