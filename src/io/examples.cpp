#include "io/examples.h"

#include <algorithm>
#include <cmath>

#include "core/project.h"
#include "core/rasterizer.h"

namespace
{
constexpr const char* projectSuffix = ".kinetik.json";
constexpr const char* previewName = "preview.png";
// Samples per pixel along each axis: the parts shrink a lot, and one sample would let their
// details flicker into jagged edges.
constexpr int thumbnailSamplesPerAxis = 4;

bool isProjectFile(const std::filesystem::path& path)
{
   return path.filename().string().ends_with(projectSuffix);
}

// The example's project file: the first one by path, so the choice does not depend on the disk.
std::filesystem::path findProjectFile(const std::filesystem::path& folder)
{
   std::vector<std::filesystem::path> found;
   std::error_code error;
   for (auto it = std::filesystem::recursive_directory_iterator(folder, error);
        !error && (it != std::filesystem::recursive_directory_iterator());
        it.increment(error))
   {
      if (it->is_regular_file() && isProjectFile(it->path()))
      {
         found.push_back(it->path());
      }
   }
   std::ranges::sort(found);
   return found.empty() ? std::filesystem::path{} : found.front();
}

std::vector<Example> examplesIn(const std::filesystem::path& examplesFolder)
{
   std::vector<Example> examples;
   std::error_code error;
   for (const auto& entry : std::filesystem::directory_iterator(examplesFolder, error))
   {
      if (!entry.is_directory())
      {
         continue;
      }
      const std::filesystem::path projectFile = findProjectFile(entry.path());
      if (projectFile.empty())
      {
         continue;
      }
      const std::filesystem::path preview = entry.path() / previewName;
      examples.push_back(
         {entry.path().filename().string(), entry.path(), projectFile, std::filesystem::exists(preview) ? preview : std::filesystem::path{}}
      );
   }
   return examples;
}

// The setup pose, scaled to fit a square of `size` pixels and centred in it.
Image renderSetupPose(const Project& project, int size)
{
   const Rig& rig = project.spine.rig;
   const Pose pose = setupPose(rig);
   const WorldPose world = solveWorld(rig, pose);
   const auto lookup = [&project](const std::string& name) { return project.image(name); };
   RenderOptions options;
   options.view = project.canvasView(project.settings.pixel.cell);
   options.hiddenSlot = project.markerSlot();
   options.samplesPerAxis = thumbnailSamplesPerAxis;
   const std::optional<CanvasBounds> bounds = drawnBounds(rig, pose, world, lookup, options);
   if (!bounds)
   {
      return {};
   }
   const double width = bounds->maxX - bounds->minX;
   const double height = bounds->maxY - bounds->minY;
   const double scale = size / std::max({width, height, 1.0});
   Affine& view = options.view;
   view.a *= scale;
   view.b *= scale;
   view.c *= scale;
   view.d *= scale;
   view.tx = (view.tx - bounds->minX) * scale + (size - width * scale) / 2;
   view.ty = (view.ty - bounds->minY) * scale + (size - height * scale) / 2;
   Image canvas(size, size);
   renderPose(rig, pose, world, lookup, options, canvas);
   return canvas;
}
}  // namespace

std::vector<Example> findExamples(const std::vector<std::filesystem::path>& examplesFolders)
{
   std::vector<Example> all;
   for (const std::filesystem::path& folder : examplesFolders)
   {
      for (Example& example : examplesIn(folder))
      {
         if (std::ranges::find(all, example.name, &Example::name) == all.end())
         {
            all.push_back(std::move(example));
         }
      }
   }
   std::ranges::sort(all, {}, &Example::name);
   return all;
}

std::expected<std::filesystem::path, std::string> copyExample(const Example& example, const std::filesystem::path& folder)
{
   std::error_code error;
   if (std::filesystem::exists(folder) && !std::filesystem::is_empty(folder, error))
   {
      return std::unexpected(folder.string() + " is not empty: choose a new folder for the copy");
   }
   std::filesystem::create_directories(folder, error);
   if (!error)
   {
      std::filesystem::copy(example.folder, folder, std::filesystem::copy_options::recursive, error);
   }
   if (error)
   {
      return std::unexpected("Cannot copy the example to " + folder.string() + ": " + error.message());
   }
   return folder / std::filesystem::relative(example.projectFile, example.folder);
}

Image exampleThumbnail(const Example& example, int size)
{
   if (!example.preview.empty())
   {
      return loadPng(example.preview).value_or(Image{});
   }
   const auto project = Project::open(example.projectFile);
   return project ? renderSetupPose(*project, size) : Image{};
}
