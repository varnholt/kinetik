#include <algorithm>

#include "core/mesh_binding.h"
#include "core/sequence_building.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/importers.h"
#include "editor/viewport_panel.h"

const RegionAttachment* Editor::shownSequence(int slot)
{
   if (!hasProject() || (slot < 0) || (slot >= static_cast<int>(pose().attachments.size())) || !pose().attachments[slot])
   {
      return nullptr;
   }
   const RegionAttachment* attachment = rig().resolveAttachment(slot, *pose().attachments[slot], shownSkin());
   return ((attachment != nullptr) && attachment->sequence) ? attachment : nullptr;
}

SequenceKey Editor::currentSequenceKey(int slot)
{
   const RegionAttachment* attachment = shownSequence(slot);
   if (attachment == nullptr)
   {
      return {};
   }
   const DeformTarget target = deformTargetOf(rig(), slot, attachment->name, shownSkin());
   if (const Animation* a = animation(); (a != nullptr) && a->sequences.contains(target))
   {
      const Keys<SequenceKey>& keys = a->sequences.at(target);
      const auto after = std::ranges::upper_bound(keys, _frame, {}, &Key<SequenceKey>::frame);
      if (after != keys.begin())
      {
         return std::prev(after)->value;
      }
   }
   const auto shown = pose().sequenceIndices.find(target);
   return {SequenceMode::Hold, (shown != pose().sequenceIndices.end()) ? shown->second : attachment->sequence->setupIndex, 1};
}

void Editor::setSequenceKey(int slot, const SequenceKey& key)
{
   const RegionAttachment* shown = shownSequence(slot);
   if (shown == nullptr)
   {
      return;
   }
   const DeformTarget target = deformTargetOf(rig(), slot, shown->name, shownSkin());
   Animation* a = animation();
   const int count = shown->sequence->count;
   edit(
      "change image",
      [&]
      {
         if (a != nullptr)
         {
            Key<SequenceKey> placed{_frame, key, {CurveType::Stepped}};
            placed.value.index = std::clamp(key.index, 0, count - 1);
            setKey(a->sequences[target], placed.frame, placed.value);
            return;
         }
         Rig& rig = _project->spine.rig;
         auto setSetup = [&](RegionAttachment& attachment)
         {
            if ((attachment.name == target.attachment) && attachment.sequence)
            {
               attachment.sequence->setupIndex = std::clamp(key.index, 0, count - 1);
            }
         };
         if (target.skin == defaultSkinName)
         {
            std::ranges::for_each(rig.slots[slot].attachments, setSetup);
            return;
         }
         for (Skin& skin : rig.skins)
         {
            for (SkinAttachment& entry : skin.attachments)
            {
               if ((skin.name == target.skin) && (entry.slot == slot))
               {
                  setSetup(entry.attachment);
               }
            }
         }
      }
   );
}

bool Editor::makeSequence(int slot, const std::vector<std::string>& pictures)
{
   // Tried on a copy first, so pictures that do not fit leave no undo step.
   Project changed = *_project;
   if (const auto made = ::makeSequence(changed, slot, pictures); !made)
   {
      showError(made.error());
      return false;
   }
   std::string name;
   editSlots("make sequence", [&] { name = ::makeSequence(*_project, slot, pictures).value_or(""); });
   showStatus(name + " plays " + std::to_string(pictures.size()) + " images now: choose how under Attachments in Properties");
   return true;
}

bool Editor::addSequencePart(const std::vector<std::filesystem::path>& files, Vec2 centre)
{
   std::vector<NamedImage> images;
   for (const std::filesystem::path& file : filesOfKinds(files, partImageKinds()))
   {
      if (auto image = loadPng(file))
      {
         const std::u8string stem = file.stem().u8string();
         images.emplace_back(std::string(stem.begin(), stem.end()), std::move(*image));
      }
   }
   if (!hasProject())
   {
      newCharacter();
      centre = stageMiddle();
   }
   Project changed = *_project;
   if (const auto added = ::addSequencePart(changed, images, centre); !added)
   {
      showError(added.error());
      return false;
   }
   if (!isRigMode())
   {
      toggleRigMode();
   }
   int slot = -1;
   editRig(
      "add picture sequence",
      [&]
      {
         slot = ::addSequencePart(*_project, images, centre).value_or(-1);
         _project->loadPalette();
      }
   );
   selectPart(slot);
   _viewportPanel->requestFit();
   showStatus("Added a part that plays " + std::to_string(images.size()) + " images: choose how under Attachments in Properties");
   return true;
}

void Editor::chooseSequenceImages()
{
   if (!hasNativeFileDialog())
   {
      _rigPathRequest = RigPathRequest::AddSequence;
      return;
   }
   askForFilesToOpen(
      FileChoice::PartImages,
      [this](const std::vector<std::filesystem::path>& files) { addSequencePart(files, _viewportPanel->partDropPoint()); }
   );
}

std::optional<SequenceKey> Editor::sequenceStart(int slot)
{
   const RegionAttachment* shown = shownSequence(slot);
   return (shown == nullptr) ? std::nullopt : firstKeyInEveryAnimation(*_project, deformTargetOf(rig(), slot, shown->name, shownSkin()));
}

void Editor::setSequenceStart(int slot, const SequenceKey& key)
{
   if (const RegionAttachment* shown = shownSequence(slot))
   {
      const DeformTarget target = deformTargetOf(rig(), slot, shown->name, shownSkin());
      edit("play images in every animation", [&] { playInEveryAnimation(*_project, target, key); });
   }
}
