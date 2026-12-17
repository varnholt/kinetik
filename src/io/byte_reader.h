#pragma once

#include <cstdint>
#include <span>
#include <string>

// Reads numbers from a file held in memory. Reading past the end gives zeros and marks the
// reader as failed, so a parser checks once at the end instead of before every field.
class ByteReader
{
public:
   enum class Order
   {
      BigEndian,
      LittleEndian
   };

   ByteReader(std::span<const uint8_t> bytes, Order order) : _bytes(bytes), _order(order)
   {
   }

   uint8_t u8()
   {
      return static_cast<uint8_t>(readUnsigned(1));
   }

   uint16_t u16()
   {
      return static_cast<uint16_t>(readUnsigned(2));
   }

   uint32_t u32()
   {
      return static_cast<uint32_t>(readUnsigned(4));
   }

   int16_t i16()
   {
      return static_cast<int16_t>(u16());
   }

   int32_t i32()
   {
      return static_cast<int32_t>(u32());
   }

   std::span<const uint8_t> bytes(size_t count)
   {
      if (!has(count))
      {
         return {};
      }
      const std::span<const uint8_t> result = _bytes.subspan(_position, count);
      _position += count;
      return result;
   }

   std::string text(size_t count)
   {
      const std::span<const uint8_t> b = bytes(count);
      return {b.begin(), b.end()};
   }

   void skip(size_t count)
   {
      bytes(count);
   }

   void seek(size_t position)
   {
      if (position > _bytes.size())
      {
         _hasFailed = true;
         position = _bytes.size();
      }
      _position = position;
   }

   size_t position() const
   {
      return _position;
   }

   size_t size() const
   {
      return _bytes.size();
   }

   bool hasFailed() const
   {
      return _hasFailed;
   }

private:
   bool has(size_t count)
   {
      if (count > (_bytes.size() - _position))
      {
         _hasFailed = true;
         _position = _bytes.size();
         return false;
      }
      return true;
   }

   uint32_t readUnsigned(size_t count)
   {
      const std::span<const uint8_t> b = bytes(count);
      uint32_t value = 0;
      for (size_t i = 0; i < b.size(); ++i)
      {
         const size_t shiftIndex = (_order == Order::BigEndian) ? (b.size() - 1 - i) : i;
         value |= static_cast<uint32_t>(b[i]) << (8 * shiftIndex);
      }
      return value;
   }

   std::span<const uint8_t> _bytes;
   Order _order;
   size_t _position = 0;
   bool _hasFailed = false;
};
