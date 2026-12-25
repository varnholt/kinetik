#include "io/file_kinds.h"

#include <algorithm>
#include <cctype>

bool hasFileKind(const std::filesystem::path& file, const std::vector<std::string>& kinds)
{
   std::string extension = file.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return std::ranges::find(kinds, extension) != kinds.end();
}
