#include "io/zip_archive.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>

#include <stb_image.h>

#include "io/byte_reader.h"

namespace
{
// Signatures and fields of the zip format (PKWARE's APPNOTE), all little-endian.
constexpr uint32_t localHeaderSignature = 0x04034b50;
constexpr uint32_t centralHeaderSignature = 0x02014b50;
constexpr uint32_t endOfDirectorySignature = 0x06054b50;
constexpr size_t endOfDirectorySize = 22;
constexpr size_t maxCommentSize = std::numeric_limits<uint16_t>::max();
constexpr uint16_t versionNeeded = 20;
constexpr uint16_t utf8NamesFlag = 1 << 11;
constexpr uint16_t storedMethod = 0;
constexpr uint16_t deflatedMethod = 8;
constexpr uint16_t firstDosDate = (1 << 5) | 1;  // 1 January 1980, the earliest a zip can say

using Bytes = std::vector<uint8_t>;

uint32_t crc32(const Bytes& bytes)
{
   static const std::array<uint32_t, 256> table = []
   {
      std::array<uint32_t, 256> entries{};
      for (uint32_t i = 0; i < entries.size(); ++i)
      {
         uint32_t value = i;
         for (int bit = 0; bit < 8; ++bit)
         {
            value = (value & 1) ? (0xedb88320u ^ (value >> 1)) : (value >> 1);
         }
         entries[i] = value;
      }
      return entries;
   }();
   uint32_t crc = 0xffffffffu;
   for (const uint8_t byte : bytes)
   {
      crc = table[(crc ^ byte) & 0xff] ^ (crc >> 8);
   }
   return crc ^ 0xffffffffu;
}

std::optional<Bytes> readFile(const std::filesystem::path& file)
{
   std::ifstream in(file, std::ios::binary);
   if (!in)
   {
      return std::nullopt;
   }
   return Bytes(std::istreambuf_iterator<char>(in), {});
}

void put16(Bytes& out, uint16_t value)
{
   out.push_back(static_cast<uint8_t>(value));
   out.push_back(static_cast<uint8_t>(value >> 8));
}

void put32(Bytes& out, uint32_t value)
{
   put16(out, static_cast<uint16_t>(value));
   put16(out, static_cast<uint16_t>(value >> 16));
}

uint32_t get32(const Bytes& in, size_t at)
{
   return in[at] | (in[at + 1] << 8) | (in[at + 2] << 16) | (static_cast<uint32_t>(in[at + 3]) << 24);
}

// The fields a local header and a central header share, from "version needed" to the name length.
void putCommonFields(Bytes& out, uint32_t crc, uint32_t size, uint16_t nameLength)
{
   put16(out, versionNeeded);
   put16(out, utf8NamesFlag);
   put16(out, storedMethod);
   put16(out, 0);  // time
   put16(out, firstDosDate);
   put32(out, crc);
   put32(out, size);  // compressed
   put32(out, size);  // uncompressed
   put16(out, nameLength);
   put16(out, 0);  // extra field length
}

std::optional<size_t> findEndOfDirectory(const Bytes& zip)
{
   if (zip.size() < endOfDirectorySize)
   {
      return std::nullopt;
   }
   const size_t last = zip.size() - endOfDirectorySize;
   const size_t first = (last > maxCommentSize) ? (last - maxCommentSize) : 0;
   for (size_t at = last + 1; at-- > first;)
   {
      if (get32(zip, at) == endOfDirectorySignature)
      {
         return at;
      }
   }
   return std::nullopt;
}

// The entry's place under the folder; empty for folders and for names that would leave it.
std::filesystem::path safeRelativePath(const std::string& name)
{
   if (name.empty() || name.ends_with('/'))
   {
      return {};
   }
   const std::filesystem::path path = std::filesystem::path(std::u8string(name.begin(), name.end())).lexically_normal();
   if (path.has_root_path() || path.empty() || (*path.begin() == ".."))
   {
      return {};
   }
   return path;
}

std::expected<Bytes, std::string> entryContents(std::span<const uint8_t> packed, uint16_t method, uint32_t size)
{
   if (method == storedMethod)
   {
      if (packed.size() != size)
      {
         return std::unexpected(std::string("it is damaged"));
      }
      return Bytes(packed.begin(), packed.end());
   }
   if (method != deflatedMethod)
   {
      return std::unexpected(std::string("it uses a kind of compression Kinetik cannot read"));
   }
   Bytes contents(size);
   const int unpacked = stbi_zlib_decode_noheader_buffer(
      reinterpret_cast<char*>(contents.data()),
      static_cast<int>(size),
      reinterpret_cast<const char*>(packed.data()),
      static_cast<int>(packed.size())
   );
   if (unpacked != static_cast<int>(size))
   {
      return std::unexpected(std::string("it is damaged"));
   }
   return contents;
}
}  // namespace

std::expected<void, std::string>
writeZip(const std::filesystem::path& zipFile, const std::filesystem::path& folder, const std::vector<std::filesystem::path>& files)
{
   Bytes zip;
   Bytes directory;
   for (const std::filesystem::path& file : files)
   {
      const std::optional<Bytes> contents = readFile(file);
      if (!contents)
      {
         return std::unexpected("Cannot read " + file.string());
      }
      const std::u8string relative = std::filesystem::relative(file, folder).generic_u8string();
      const std::string name(relative.begin(), relative.end());
      const uint32_t crc = crc32(*contents);
      const auto size = static_cast<uint32_t>(contents->size());
      const auto nameLength = static_cast<uint16_t>(name.size());
      const auto offset = static_cast<uint32_t>(zip.size());

      put32(zip, localHeaderSignature);
      putCommonFields(zip, crc, size, nameLength);
      zip.insert(zip.end(), name.begin(), name.end());
      zip.insert(zip.end(), contents->begin(), contents->end());

      put32(directory, centralHeaderSignature);
      put16(directory, versionNeeded);  // made by
      putCommonFields(directory, crc, size, nameLength);
      put16(directory, 0);  // comment length
      put16(directory, 0);  // disk
      put16(directory, 0);  // internal attributes
      put32(directory, 0);  // external attributes
      put32(directory, offset);
      directory.insert(directory.end(), name.begin(), name.end());
   }
   const auto directoryOffset = static_cast<uint32_t>(zip.size());
   zip.insert(zip.end(), directory.begin(), directory.end());
   put32(zip, endOfDirectorySignature);
   put16(zip, 0);  // this disk
   put16(zip, 0);  // the directory's disk
   put16(zip, static_cast<uint16_t>(files.size()));
   put16(zip, static_cast<uint16_t>(files.size()));
   put32(zip, static_cast<uint32_t>(directory.size()));
   put32(zip, directoryOffset);
   put16(zip, 0);  // comment length

   std::ofstream out(zipFile, std::ios::binary);
   out.write(reinterpret_cast<const char*>(zip.data()), static_cast<std::streamsize>(zip.size()));
   if (!out)
   {
      return std::unexpected("Cannot write " + zipFile.string());
   }
   return {};
}

std::expected<std::vector<std::filesystem::path>, std::string>
extractZip(const std::filesystem::path& zipFile, const std::filesystem::path& folder)
{
   const std::string notAZip = zipFile.filename().string() + " is not a zip archive Kinetik can read";
   const std::optional<Bytes> zip = readFile(zipFile);
   if (!zip)
   {
      return std::unexpected("Cannot read " + zipFile.string());
   }
   const std::optional<size_t> end = findEndOfDirectory(*zip);
   if (!end)
   {
      return std::unexpected(notAZip);
   }
   ByteReader directory(*zip, ByteReader::Order::LittleEndian);
   directory.seek(*end + 10);
   const uint16_t entries = directory.u16();
   directory.skip(4);  // the directory's size
   directory.seek(directory.u32());
   std::vector<std::filesystem::path> extracted;
   for (uint16_t i = 0; i < entries; ++i)
   {
      if (directory.u32() != centralHeaderSignature)
      {
         return std::unexpected(notAZip);
      }
      directory.skip(6);  // versions, flags
      const uint16_t method = directory.u16();
      directory.skip(8);  // time, date, checksum
      const uint32_t packedSize = directory.u32();
      const uint32_t size = directory.u32();
      const uint16_t nameLength = directory.u16();
      const size_t extraLength = directory.u16();
      const size_t commentLength = directory.u16();
      directory.skip(8);  // disk, attributes
      const uint32_t localHeader = directory.u32();
      const std::string name = directory.text(nameLength);
      directory.skip(extraLength + commentLength);
      if (directory.hasFailed())
      {
         return std::unexpected(notAZip);
      }

      const std::filesystem::path relative = safeRelativePath(name);
      if (relative.empty())
      {
         continue;
      }
      ByteReader local(*zip, ByteReader::Order::LittleEndian);
      local.seek(localHeader);
      const bool isLocalHeader = (local.u32() == localHeaderSignature);
      local.skip(22);  // up to the lengths of the name and the extra field
      const size_t skipped = static_cast<size_t>(local.u16()) + local.u16();
      local.skip(skipped);
      const std::span<const uint8_t> packed = local.bytes(packedSize);
      if (!isLocalHeader || local.hasFailed())
      {
         return std::unexpected(notAZip);
      }
      const auto contents = entryContents(packed, method, size);
      if (!contents)
      {
         return std::unexpected("Cannot unpack " + name + " from " + zipFile.filename().string() + ": " + contents.error());
      }
      const std::filesystem::path file = folder / relative;
      std::error_code error;
      std::filesystem::create_directories(file.parent_path(), error);
      std::ofstream out(file, std::ios::binary);
      out.write(reinterpret_cast<const char*>(contents->data()), static_cast<std::streamsize>(contents->size()));
      if (!out)
      {
         return std::unexpected("Cannot write " + file.string());
      }
      extracted.push_back(file);
   }
   return extracted;
}
