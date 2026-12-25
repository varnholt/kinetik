#pragma once

#include <set>
#include <string>
#include <vector>

#include "core/background_job.h"
#include "core/project.h"
#include "exporters/export_all.h"

// Writes an export on a thread of its own, from a copy of the project, so the editor stays
// responsive while smooth frames render; it can be cancelled.
class ExportTask : public BackgroundJob<ExportReport>
{
public:
   // Exports the animations of `project` named in `animationNames`, in `skins`, with the `chosen` formats.
   void start(Project project, std::set<std::string> animationNames, std::vector<int> skins, std::vector<const Exporter*> chosen);
};
