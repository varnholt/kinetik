#include "exporters/exporter_registry.h"

#include <algorithm>

#include "exporters/animation_exporters.h"
#include "exporters/sheet_exporters.h"
#include "exporters/smooth_exporters.h"
#include "exporters/spine_runtime_exporter.h"
#include "exporters/web_page_exporter.h"

namespace
{
std::vector<std::unique_ptr<Exporter>> builtInExporters()
{
   std::vector<std::unique_ptr<Exporter>> list;
   list.push_back(std::make_unique<EngineSpritesetExporter>());
   list.push_back(std::make_unique<AsepriteSheetExporter>());
   list.push_back(std::make_unique<GifExporter>());
   list.push_back(std::make_unique<SpriteFramesExporter>());
   list.push_back(std::make_unique<LargeFramesExporter>());
   list.push_back(std::make_unique<SpineRuntimeExporter>());
   list.push_back(std::make_unique<PngSequenceExporter>());
   list.push_back(std::make_unique<VideoExporter>());
   list.push_back(std::make_unique<WebPageExporter>());
   return list;
}

std::vector<std::unique_ptr<Exporter>>& registry()
{
   static std::vector<std::unique_ptr<Exporter>> list = builtInExporters();
   return list;
}
}  // namespace

const std::vector<std::unique_ptr<Exporter>>& exporters()
{
   return registry();
}

const Exporter* findExporter(std::string_view id)
{
   const auto& list = registry();
   const auto it = std::ranges::find_if(list, [id](const auto& exporter) { return exporter->id() == id; });
   return (it == list.end()) ? nullptr : it->get();
}

std::optional<std::string> chooseOnlyFormats(ExportSettings& settings, const std::vector<std::string>& ids)
{
   for (const std::string& id : ids)
   {
      if (findExporter(id) == nullptr)
      {
         return id;
      }
   }
   for (const auto& exporter : registry())
   {
      exporter->setChosen(settings, std::ranges::find(ids, exporter->id()) != ids.end());
   }
   return std::nullopt;
}

void addExporter(std::unique_ptr<Exporter> exporter)
{
   registry().push_back(std::move(exporter));
}

void removeExporter(std::string_view id)
{
   std::erase_if(registry(), [id](const auto& exporter) { return exporter->id() == id; });
}

bool makesPixelArt(const ExportSettings& settings)
{
   return std::ranges::any_of(
      registry(), [&settings](const auto& exporter) { return (exporter->style() == OutputStyle::PixelArt) && exporter->isChosen(settings); }
   );
}
