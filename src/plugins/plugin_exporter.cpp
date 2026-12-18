#include "plugins/plugin_exporter.h"

#include <fstream>
#include <memory>

#include "exporters/exporter_registry.h"

PluginExporter::PluginExporter(PluginExporterSpec spec) : _spec(std::move(spec))
{
}

std::string_view PluginExporter::id() const
{
   return _spec.id;
}

std::string_view PluginExporter::label() const
{
   return _spec.label;
}

std::vector<std::string_view> PluginExporter::fileKinds() const
{
   return {_spec.fileKinds.begin(), _spec.fileKinds.end()};
}

OutputStyle PluginExporter::style() const
{
   return _spec.style;
}

bool PluginExporter::runsOnAnyThread() const
{
   return false;  // scripts run in the editor's Lua state
}

bool PluginExporter::isChosen(const ExportSettings& settings) const
{
   return settings.pluginFormats.contains(_spec.id);
}

void PluginExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   if (isChosen)
   {
      settings.pluginFormats.insert(_spec.id);
   }
   else
   {
      settings.pluginFormats.erase(_spec.id);
   }
}

void PluginExporter::exportSkin(ExportJob& job) const
{
   if (_spec.exportSkin)
   {
      _spec.exportSkin(job);
   }
}

void PluginExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   if (_spec.exportAnimation)
   {
      _spec.exportAnimation(job, animation);
   }
}

std::string addPluginExporter(PluginExporterSpec spec)
{
   if (spec.id.empty())
   {
      return "An export format needs an id";
   }
   if (findExporter(spec.id) != nullptr)
   {
      return "There is already an export format " + spec.id;
   }
   addExporter(std::make_unique<PluginExporter>(std::move(spec)));
   return {};
}

std::filesystem::path pathInExportFolder(const ExportJob& job, const std::string& relative)
{
   const std::filesystem::path path = std::filesystem::path(relative).lexically_normal();
   const bool leavesFolder = path.empty() || path.has_root_path() || (path.begin()->string() == "..");
   return leavesFolder ? std::filesystem::path() : (job.folder() / path);
}

const Animation* findJobAnimation(const ExportJob& job, const std::string& name)
{
   for (const Animation* animation : job.animations())
   {
      if (animation->name == name)
      {
         return animation;
      }
   }
   return nullptr;
}

bool writeJobText(ExportJob& job, const std::string& relative, const std::string& text)
{
   const std::filesystem::path path = pathInExportFolder(job, relative);
   if (path.empty())
   {
      job.addError("A plugin may write only inside the export folder: " + relative);
      return false;
   }
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   std::ofstream out(path, std::ios::binary);
   out << text;
   const bool isWritten = out.good();
   job.record(isWritten, path);
   return isWritten;
}

bool writeJobSprite(ExportJob& job, const Animation& animation, int index, const std::string& relative)
{
   const std::filesystem::path path = pathInExportFolder(job, relative);
   const SpriteFrames& sprites = job.sprites(animation);
   if (path.empty() || (index < 0) || (index >= static_cast<int>(sprites.frames.size())))
   {
      job.addError("A plugin asked for sprite " + std::to_string(index) + " of " + animation.name + " as " + relative);
      return false;
   }
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   job.writePng(sprites.frames[static_cast<size_t>(index)], path);
   return true;
}
