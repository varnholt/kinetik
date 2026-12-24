#include <string>

#include "core/physics.h"
#include "core/sway.h"
#include "editor/editor.h"
#include "editor/sway_properties.h"

// Follow-through: making a strand of bones sway, stopping it, and baking the sway into keys.

void Editor::registerSwayCommands()
{
   auto canSway = [this]
   { return hasProject() && !swayableBones(rig(), _selectedBone).empty() && (rig().physicsConstraintOn(_selectedBone) < 0); };
   // Only on a bone that sways itself, so stopping a strand never reaches the strands beside it.
   auto doesSway = [this] { return hasProject() && (_selectedBone >= 0) && (rig().physicsConstraintOn(_selectedBone) >= 0); };
   auto hasSwayToBake = [this] { return (animation() != nullptr) && hasSway(rig(), *animation()); };

   addCommand(
      swayCommand::add,
      "",
      0,
      [this]
      {
         const int bone = _selectedBone;
         int count = 0;
         edit("sway " + rig().bones[bone].name, [&] { count = makeSway(_project->spine.rig, bone, swayStyles().front()); });
         showStatus(
            std::to_string(count) + ((count == 1) ? " bone sways" : " bones sway") + ": play an animation to see it follow through"
         );
      },
      canSway
   );
   addCommand(
      swayCommand::remove,
      "",
      0,
      [this]
      {
         const int bone = _selectedBone;
         edit("stop the sway of " + rig().bones[bone].name, [&] { removeSway(_project->spine.rig, _project->spine.animations, bone); });
      },
      doesSway
   );
   addCommand(
      swayCommand::bake,
      "",
      0,
      [this]
      {
         edit("bake the sway", [this] { bakeSwayToKeys(rig(), *animation()); });
         showStatus("The sway is keys now: edit it like any motion");
      },
      hasSwayToBake,
      CommandContext::Animating
   );
}
