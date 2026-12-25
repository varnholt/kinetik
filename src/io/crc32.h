#pragma once

#include <cstdint>
#include <span>

// The CRC-32 checksum of zip and PNG files (the polynomial of ISO 3309). Pass the checksum of the
// bytes before as `previous` to continue it: crc32(b, crc32(a)) is the checksum of a followed by b.
uint32_t crc32(std::span<const uint8_t> bytes, uint32_t previous = 0);
