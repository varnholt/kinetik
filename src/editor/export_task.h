#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "core/project.h"
#include "exporters/export_all.h"

// Writes an export on a thread of its own, from a copy of the project, so the editor stays
// responsive while smooth frames render; it can be cancelled.
class ExportTask
{
public:
   ExportTask() = default;
   ~ExportTask();
   ExportTask(const ExportTask&) = delete;
   ExportTask& operator=(const ExportTask&) = delete;

   // Exports every animation of `project` in `skins` with the `chosen` formats.
   void start(Project project, std::vector<int> skins, std::vector<const Exporter*> chosen);
   void cancel();

   bool isRunning() const;
   bool isCancelled() const
   {
      return _progress.isCancelled;
   }

   // The share of the animations written so far (0..1).
   float progress() const;

   // The report once the export has finished; empty while it runs and after it was taken.
   std::optional<ExportReport> takeReport();

private:
   void join();

   std::unique_ptr<Project> _project;
   ExportProgress _progress;
   mutable std::mutex _mutex;
   std::optional<ExportReport> _report;
   bool _isRunning = false;
   std::thread _thread;
};
