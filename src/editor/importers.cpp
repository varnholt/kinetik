#include "editor/importers.h"

#include <algorithm>
#include <cctype>
#include <system_error>

const std::vector<std::string>& partImageKinds()
{
   static const std::vector<std::string> kinds{".png"};
   return kinds;
}

bool hasFileKind(const std::filesystem::path& file, const std::vector<std::string>& kinds)
{
   std::string extension = file.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return std::ranges::find(kinds, extension) != kinds.end();
}

bool Importer::reads(const std::filesystem::path& file) const
{
   return (!isAvailable || isAvailable()) && hasFileKind(file, fileKinds);
}

void ImporterRegistry::add(Importer importer)
{
   _importers.push_back(std::move(importer));
}

const Importer* ImporterRegistry::forFile(const std::filesystem::path& file, bool hasProject) const
{
   const auto it = std::ranges::find_if(
      _importers,
      [&](const Importer& importer) { return !importer.takesManyFiles && (hasProject || !importer.needsProject) && importer.reads(file); }
   );
   return (it == _importers.end()) ? nullptr : &*it;
}

std::vector<std::filesystem::path> filesOfKinds(const std::vector<std::filesystem::path>& files, const std::vector<std::string>& kinds)
{
   std::vector<std::filesystem::path> result;
   for (const std::filesystem::path& file : files)
   {
      std::error_code error;
      if (std::filesystem::is_directory(file, error))
      {
         std::vector<std::filesystem::path> inFolder;
         for (const auto& entry : std::filesystem::directory_iterator(file, error))
         {
            if (entry.is_regular_file() && hasFileKind(entry.path(), kinds))
            {
               inFolder.push_back(entry.path());
            }
         }
         std::ranges::sort(inFolder);
         result.insert(result.end(), inFolder.begin(), inFolder.end());
      }
      else if (hasFileKind(file, kinds))
      {
         result.push_back(file);
      }
   }
   return result;
}
