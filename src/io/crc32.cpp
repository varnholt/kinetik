#include "io/crc32.h"

#include <array>

namespace
{
constexpr uint32_t reversedPolynomial = 0xedb88320u;

const std::array<uint32_t, 256>& crcTable()
{
   static const std::array<uint32_t, 256> table = []
   {
      std::array<uint32_t, 256> entries{};
      for (uint32_t i = 0; i < entries.size(); ++i)
      {
         uint32_t value = i;
         for (int bit = 0; bit < 8; ++bit)
         {
            value = ((value & 1u) != 0) ? (reversedPolynomial ^ (value >> 1)) : (value >> 1);
         }
         entries[i] = value;
      }
      return entries;
   }();
   return table;
}
}  // namespace

uint32_t crc32(std::span<const uint8_t> bytes, uint32_t previous)
{
   const std::array<uint32_t, 256>& table = crcTable();
   uint32_t crc = ~previous;
   for (const uint8_t byte : bytes)
   {
      crc = table[(crc ^ byte) & 0xffu] ^ (crc >> 8);
   }
   return ~crc;
}
