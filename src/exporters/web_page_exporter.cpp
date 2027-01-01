#include "exporters/web_page_exporter.h"

#include <cstddef>
#include <fstream>

#include "exporters/spine_runtime_exporter.h"
#include "exporters/web_page_data.h"

// resources/web_player.html, as CMake embeds it.
extern const unsigned char webPlayerPage[];
extern const std::size_t webPlayerPage_size;

namespace
{
constexpr std::string_view dataPlace = "@KINETIK_DATA@";

// The JSON as it may stand inside a page's script element, whatever the names in it say.
std::string scriptSafe(const nlohmann::ordered_json& json)
{
   std::string text = json.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
   for (size_t at = text.find('<'); at != std::string::npos; at = text.find('<', at))
   {
      text.replace(at, 1, "\\u003c");
   }
   return text;
}

std::string pageWith(const nlohmann::ordered_json& data)
{
   std::string page(reinterpret_cast<const char*>(webPlayerPage), webPlayerPage_size);
   page.replace(page.find(dataPlace), dataPlace.size(), scriptSafe(data));
   return page;
}
}  // namespace

std::string_view WebPageExporter::id() const
{
   return "web";
}

std::string_view WebPageExporter::label() const
{
   return "Web page that plays the character";
}

std::vector<std::string_view> WebPageExporter::fileKinds() const
{
   return {".html"};
}

OutputStyle WebPageExporter::style() const
{
   return OutputStyle::Smooth;
}

bool WebPageExporter::isChosen(const ExportSettings& settings) const
{
   return settings.webPage;
}

void WebPageExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.webPage = isChosen;
}

void WebPageExporter::exportSkin(ExportJob& job) const
{
   // The page holds every skin; with every skin exported, the main folder has it.
   if (job.settings().everySkin && (job.skin() != defaultSkin))
   {
      return;
   }
   const std::string name = runtimeSkeletonName(job.project());
   nlohmann::ordered_json data = webPageData(job.project(), job.animations(), job.skin());
   data["name"] = name;
   const auto path = job.folder() / (name + ".html");
   std::ofstream out(path, std::ios::binary);
   out << pageWith(data);
   job.record(static_cast<bool>(out), path);
}
