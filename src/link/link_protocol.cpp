#include "link/link_protocol.h"

#include <array>

#include <nlohmann/json.hpp>

namespace
{
using Json = nlohmann::json;

constexpr std::string_view base64Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr char base64Padding = '=';
constexpr int bitsPerBase64Digit = 6;
constexpr uint32_t base64DigitMask = 0x3f;
constexpr int bitsPerByte = 8;
constexpr uint32_t byteMask = 0xff;

struct Encoder
{
   Json operator()(const LinkHello& hello) const
   {
      Json json{{"type", "hello"}, {"protocol", hello.protocol}, {"name", hello.name}};
      if (hello.acceptsAgents)
      {
         json["agents"] = true;
      }
      return json;
   }

   Json operator()(const LinkChanged& changed) const
   {
      return {{"type", "changed"}, {"revision", changed.revision}};
   }

   Json operator()(const LinkSnapshot& snapshot) const
   {
      Json pages = Json::array();
      for (const LinkFile& page : snapshot.pages)
      {
         pages.push_back({{"name", page.name}, {"png", encodeBase64(page.bytes)}});
      }
      return {
         {"type", "snapshot"},
         {"revision", snapshot.revision},
         {"name", snapshot.name},
         {"skeleton", snapshot.skeleton},
         {"atlas", snapshot.atlas},
         {"pages", pages}
      };
   }

   Json operator()(const LinkPlayback& playback) const
   {
      return {
         {"type", "playback"},
         {"animation", playback.animation},
         {"frame", playback.frame},
         {"seconds", playback.seconds},
         {"playing", playback.isPlaying}
      };
   }

   Json operator()(const LinkPlayRequest& request) const
   {
      return {{"type", "play"}, {"animation", request.animation}};
   }

   Json operator()(const LinkToolCall& call) const
   {
      return {{"type", "tool"}, {"id", call.id}, {"name", call.name}, {"arguments", Json::parse(call.arguments, nullptr, false)}};
   }

   Json operator()(const LinkToolResult& answer) const
   {
      return {{"type", "tool_result"}, {"id", answer.id}, {"result", Json::parse(answer.result, nullptr, false)}};
   }
};

std::optional<LinkSnapshot> decodeSnapshot(const Json& json)
{
   LinkSnapshot snapshot{
      json.value("revision", uint64_t{0}), json.value("name", ""), json.value("skeleton", ""), json.value("atlas", ""), {}
   };
   for (const Json& page : json.value("pages", Json::array()))
   {
      auto bytes = decodeBase64(page.value("png", ""));
      if (!bytes)
      {
         return std::nullopt;
      }
      snapshot.pages.push_back({page.value("name", ""), std::move(*bytes)});
   }
   return snapshot;
}

std::optional<LinkMessage> decodeObject(const Json& json)
{
   const std::string type = json.value("type", "");
   if (type == "hello")
   {
      return LinkHello{json.value("protocol", 0), json.value("name", ""), json.value("agents", false)};
   }
   if (type == "changed")
   {
      return LinkChanged{json.value("revision", uint64_t{0})};
   }
   if (type == "snapshot")
   {
      return decodeSnapshot(json);
   }
   if (type == "playback")
   {
      return LinkPlayback{json.value("animation", ""), json.value("frame", 0), json.value("seconds", 0.0), json.value("playing", false)};
   }
   if (type == "play")
   {
      return LinkPlayRequest{json.value("animation", "")};
   }
   if (type == "tool")
   {
      return LinkToolCall{json.value("id", uint64_t{0}), json.value("name", ""), json.value("arguments", Json::object()).dump()};
   }
   if (type == "tool_result")
   {
      return LinkToolResult{json.value("id", uint64_t{0}), json.value("result", Json::object()).dump()};
   }
   return std::nullopt;
}
}  // namespace

std::string encodeLinkMessage(const LinkMessage& message)
{
   return std::visit(Encoder{}, message).dump() + '\n';
}

std::optional<LinkMessage> decodeLinkMessage(std::string_view line)
{
   const Json json = Json::parse(line, nullptr, false);
   if (!json.is_object())
   {
      return std::nullopt;
   }
   try
   {
      return decodeObject(json);
   }
   catch (const Json::exception&)
   {
      return std::nullopt;  // a field of the wrong kind
   }
}

std::string encodeBase64(std::string_view bytes)
{
   std::string text;
   text.reserve(((bytes.size() + 2) / 3) * 4);
   uint32_t bits = 0;
   int bitCount = 0;
   for (const char byte : bytes)
   {
      bits = (bits << bitsPerByte) | (static_cast<uint32_t>(static_cast<unsigned char>(byte)));
      bitCount += bitsPerByte;
      while (bitCount >= bitsPerBase64Digit)
      {
         bitCount -= bitsPerBase64Digit;
         text += base64Alphabet[(bits >> bitCount) & base64DigitMask];
      }
   }
   if (bitCount > 0)
   {
      text += base64Alphabet[(bits << (bitsPerBase64Digit - bitCount)) & base64DigitMask];
   }
   while ((text.size() % 4) != 0)
   {
      text += base64Padding;
   }
   return text;
}

std::optional<std::string> decodeBase64(std::string_view text)
{
   std::array<int, 256> values{};
   values.fill(-1);
   for (size_t i = 0; i < base64Alphabet.size(); ++i)
   {
      values[static_cast<unsigned char>(base64Alphabet[i])] = static_cast<int>(i);
   }
   std::string bytes;
   uint32_t bits = 0;
   int bitCount = 0;
   for (const char digit : text)
   {
      if (digit == base64Padding)
      {
         break;
      }
      const int value = values[static_cast<unsigned char>(digit)];
      if (value < 0)
      {
         return std::nullopt;
      }
      bits = (bits << bitsPerBase64Digit) | static_cast<uint32_t>(value);
      bitCount += bitsPerBase64Digit;
      if (bitCount >= bitsPerByte)
      {
         bitCount -= bitsPerByte;
         bytes += static_cast<char>((bits >> bitCount) & byteMask);
      }
   }
   return bytes;
}

std::optional<std::string> LineReader::nextLine()
{
   while (true)
   {
      const size_t end = _buffer.find('\n');
      if (end == std::string::npos)
      {
         if (_buffer.size() > _maxLineLength)
         {
            _buffer.clear();
            _isSkippingLongLine = true;
         }
         return std::nullopt;
      }
      std::string line = _buffer.substr(0, end);
      _buffer.erase(0, end + 1);
      if (_isSkippingLongLine || (line.size() > _maxLineLength))
      {
         _isSkippingLongLine = false;
         continue;
      }
      if (!line.empty() && (line.back() == '\r'))
      {
         line.pop_back();
      }
      return line;
   }
}
