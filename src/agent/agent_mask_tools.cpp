#include <algorithm>
#include <filesystem>
#include <utility>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/clipping.h"
#include "core/masks.h"
#include "core/mesh_binding.h"
#include "core/sequence_building.h"
#include "editor/editor.h"

// Masks and sequence pictures: making and changing them as the Properties panel does.

namespace
{
// The slot and mask with this name; a mask made in Kinetik has its slot's name.
std::pair<int, const ClippingAttachment*> maskNamed(const Rig& rig, const std::string& name)
{
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      if (const ClippingAttachment* mask = rig.findClipping(static_cast<int>(slot), name))
      {
         return {static_cast<int>(slot), mask};
      }
   }
   throw ToolError("there is no mask " + name);
}

Json describeMask(const Rig& rig, int slot, const ClippingAttachment& mask)
{
   Json corners = Json::array();
   for (const Vec2& corner : clippingOutline(mask, setupWorld(rig)))
   {
      corners.push_back(readablePoint(corner));
   }
   const MaskedParts parts = partsCutBy(rig, slot, mask);
   return {
      {"mask", mask.name},
      {"bone", rig.bones[rig.slots[slot].bone].name},
      {"cuts_from", (parts.first >= 0) ? Json(rig.slots[parts.first].name) : Json()},
      {"cuts_to", (parts.last >= 0) ? Json(rig.slots[parts.last].name) : Json()},
      {"corners", corners}
   };
}

int picturePartNamed(const Rig& rig, const std::string& name)
{
   const int slot = partNamed(rig, name);
   if (!isPictureSlot(rig, slot))
   {
      throw ToolError(name + " has no picture a mask could cut");
   }
   return slot;
}

// Applies corners, range and name of `arguments` to the mask; returns its description.
Json changeMask(Editor& editor, int slot, std::string name, const Json& arguments)
{
   const Rig& rig = editor.rig();
   if (arguments.contains("corners"))
   {
      std::vector<Vec2> corners;
      for (const Json& corner : arguments["corners"])
      {
         corners.push_back(pointFrom(corner));
      }
      editor.setMaskCorners(slot, name, corners);
   }
   if (arguments.contains("cuts_from") || arguments.contains("cuts_to"))
   {
      const MaskedParts now = partsCutBy(rig, slot, *rig.findClipping(slot, name));
      const int first = arguments.contains("cuts_from") ? picturePartNamed(rig, arguments["cuts_from"].get<std::string>()) : now.first;
      const int last = arguments.contains("cuts_to") ? picturePartNamed(rig, arguments["cuts_to"].get<std::string>()) : now.last;
      slot = editor.setMaskedParts(slot, name, (first < 0) ? last : first, (last < 0) ? first : last);
   }
   if (const std::string wanted = arguments.value("name", name); wanted != name)
   {
      if (!editor.renameMask(slot, name, wanted))
      {
         throw ToolError("the name " + wanted + " is taken");
      }
      name = wanted;
   }
   return textResult(describeMask(rig, slot, *rig.findClipping(slot, name)).dump());
}

Json maskProperties(Json properties)
{
   properties["corners"] = {
      {"type", "array"}, {"items", pointProperty("Rig point of the setup pose")}, {"minItems", 3}, {"description", "Its outline, in order"}
   };
   properties["cuts_from"] = stringProperty("The first part it cuts, in the draw order from back to front");
   properties["cuts_to"] = stringProperty("The last part it cuts; parts in front of it show whole");
   properties["name"] = stringProperty("Its name");
   return properties;
}

void checkCorners(const Json& arguments)
{
   if (arguments.contains("corners") && (!arguments["corners"].is_array() || (arguments["corners"].size() < minimumOutlineCorners)))
   {
      throw ToolError("a mask needs at least three corners");
   }
}
}  // namespace

void AgentTools::addMaskTools()
{
   add(
      {"add_mask",
       std::string("Adds a mask on a bone: of the parts it cuts, only what is inside its outline shows. Without more arguments it "
                   "runs around the bone's picture and cuts that. Show and hide it per frame with set_keys (the mask's part, picture). "
       ) + rigSpaceNote,
       objectSchema(maskProperties({{"bone", stringProperty("The bone it moves with")}}), {"bone"})},
      [this](const Json& arguments)
      {
         const Rig& rig = openProject(_editor).spine.rig;
         const int bone = boneNamed(rig, arguments.at("bone").get<std::string>());
         checkCorners(arguments);
         const int slot = _editor.addMaskToBone(bone);
         return changeMask(_editor, slot, rig.slots[slot].name, arguments);
      }
   );
   add(
      {"set_mask",
       std::string("Changes a mask's outline, the parts it cuts or its name; returns it as it is then. ") + rigSpaceNote,
       objectSchema(maskProperties({{"mask", stringProperty("The mask")}}), {"mask"})},
      [this](const Json& arguments)
      {
         const auto [slot, mask] = maskNamed(openProject(_editor).spine.rig, arguments.at("mask").get<std::string>());
         checkCorners(arguments);
         return changeMask(_editor, slot, mask->name, arguments);
      }
   );
   add(
      {"delete_mask", "Deletes a mask.", objectSchema({{"mask", stringProperty("The mask")}}, {"mask"})},
      [this](const Json& arguments)
      {
         const std::string name = arguments.at("mask").get<std::string>();
         _editor.removeMask(maskNamed(openProject(_editor).spine.rig, name).first, name);
         return textResult("Deleted " + name);
      }
   );
   add(
      {"make_sequence",
       "Makes one picture that plays numbered images (flame_01, flame_02, ...): of a part's own pictures, or as a new part from PNG "
       "files. Then key how it plays with set_keys (images), or give plays to play it in every animation.",
       objectSchema(
          {{"part", stringProperty("A part that has the numbered pictures")},
           {"images", stringListProperty("Or PNG files, or folders of them, for a new part")},
           {"at", pointProperty("Optional, with images: where the new part goes in rig space")},
           {"setup_image", integerProperty("Optional: the image shown without animation, from 1")},
           {"plays",
            {{"type", "string"},
             {"enum", {"hold", "once", "loop", "pingpong", "onceReverse", "loopReverse", "pingpongReverse"}},
             {"description", "Optional: how it plays in every animation, from the first frame on"}}},
           {"frames_each", numberProperty("Optional, with plays: animation frames each image shows, default 1")}}
       )},
      [this](const Json& arguments)
      {
         int slot = -1;
         if (arguments.contains("part"))
         {
            const Rig& rig = openProject(_editor).spine.rig;
            slot = partNamed(rig, arguments["part"].get<std::string>());
            if (!_editor.makeSequence(slot, numberedPictures(rig, slot)))
            {
               throw ToolError(_editor.statusMessage());
            }
         }
         else
         {
            std::vector<std::filesystem::path> files;
            for (const Json& image : arguments.at("images"))
            {
               files.emplace_back(image.get<std::string>());
            }
            openProject(_editor);
            if (!_editor.addSequencePart(files, arguments.contains("at") ? pointFrom(arguments["at"]) : _editor.stageMiddle()))
            {
               throw ToolError(_editor.statusMessage());
            }
            slot = _editor.selectedPart();
         }
         // Without an animation open, the choices are the setup image and the start of every animation.
         const int open = _editor.animationIndex();
         _editor.selectAnimation(-1);
         if (arguments.contains("setup_image"))
         {
            _editor.setSequenceKey(slot, {SequenceMode::Hold, arguments["setup_image"].get<int>() - 1, 1});
         }
         if (arguments.contains("plays"))
         {
            _editor.setSequenceStart(
               slot, {sequenceModeNamed(arguments["plays"].get<std::string>()), 0, std::max(0.1, arguments.value("frames_each", 1.0))}
            );
         }
         _editor.selectAnimation(open);
         const SlotData& part = _editor.rig().slots[slot];
         return textResult(Json{{"part", part.name}, {"shows", part.setupAttachment.value_or("")}}.dump());
      }
   );
}
