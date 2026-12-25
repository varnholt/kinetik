#include <algorithm>

#include "core/mesh_binding.h"
#include "editor/editor.h"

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