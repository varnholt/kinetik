#include "editor/export_task.h"

#include <memory>

void ExportTask::start(Project project, std::set<std::string> animationNames, std::vector<int> skins, std::vector<const Exporter*> chosen)
{
   // Copies of a palette share its colour lookup; the export gets its own, since the editor
   // keeps using the original on its thread.
   project.palette = Palette(project.palette.colors(), project.palette.ignoredIndex(), project.palette.lineIndex());
   startWork(
      [exported = std::make_shared<const Project>(std::move(project)),
       animationNames = std::move(animationNames),
       skins = std::move(skins),
       chosen = std::move(chosen)](JobProgress& progress)
      {
         std::vector<const Animation*> animations;
         for (const Animation& animation : exported->spine.animations)
         {
            if (animationNames.contains(animation.name))
            {
               animations.push_back(&animation);
            }
         }
         return exportAnimations(*exported, animations, skins, chosen, progress);
      }
   );
}
