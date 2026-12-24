#include "editor/export_task.h"

ExportTask::~ExportTask()
{
   cancel();
   join();
}

void ExportTask::start(Project project, std::set<std::string> animationNames, std::vector<int> skins, std::vector<const Exporter*> chosen)
{
   cancel();
   join();
   // Copies of a palette share its colour lookup; the export gets its own, since the editor
   // keeps using the original on its thread.
   project.palette = Palette(project.palette.colors(), project.palette.ignoredIndex(), project.palette.lineIndex());
   _project = std::make_unique<Project>(std::move(project));
   _progress.done = 0;
   _progress.total = 0;
   _progress.isCancelled = false;
   {
      const std::lock_guard lock(_mutex);
      _report.reset();
      _isRunning = true;
   }
   _thread = std::thread(
      [this, animationNames = std::move(animationNames), skins = std::move(skins), chosen = std::move(chosen)]
      {
         std::vector<const Animation*> animations;
         for (const Animation& animation : _project->spine.animations)
         {
            if (animationNames.contains(animation.name))
            {
               animations.push_back(&animation);
            }
         }
         ExportReport report = exportAnimations(*_project, animations, skins, chosen, _progress);
         const std::lock_guard lock(_mutex);
         _report = std::move(report);
         _isRunning = false;
      }
   );
}

void ExportTask::cancel()
{
   _progress.isCancelled = true;
}

bool ExportTask::isRunning() const
{
   const std::lock_guard lock(_mutex);
   return _isRunning;
}

float ExportTask::progress() const
{
   const int total = _progress.total;
   return (total > 0) ? static_cast<float>(_progress.done) / static_cast<float>(total) : 0.0f;
}

std::optional<ExportReport> ExportTask::takeReport()
{
   std::optional<ExportReport> report;
   {
      const std::lock_guard lock(_mutex);
      report.swap(_report);
   }
   if (report)
   {
      join();
   }
   return report;
}

void ExportTask::join()
{
   if (_thread.joinable())
   {
      _thread.join();
   }
}
