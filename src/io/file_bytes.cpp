#include "io/file_bytes.h"

#include <fstream>
#include <iterator>

std::optional<std::vector<uint8_t>> readFileBytes(const std::filesystem::path& file)
{
   std::ifstream in(file, std::ios::binary);
   if (!in)
   {
      return std::nullopt;
   }
   return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

bool writeFileBytes(const std::filesystem::path& file, std::span<const uint8_t> bytes)
{
   return writeFileBytes(file, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

bool writeFileBytes(const std::filesystem::path& file, std::string_view bytes)
{
   if (file.has_parent_path())
   {
      std::error_code ignored;
      std::filesystem::create_directories(file.parent_path(), ignored);
   }
   std::ofstream out(file, std::ios::binary);
   out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
   return static_cast<bool>(out);
}
