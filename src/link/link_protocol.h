#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The live link protocol (link/PROTOCOL.md): one JSON object per line over TCP. Kinetik is the
// server; games connect, get the character, and get it again after every edit.

constexpr int linkProtocolVersion = 1;
constexpr uint16_t defaultLinkPort = 7531;
// Games and agents send short requests; Kinetik drops longer lines.
constexpr size_t maxLinkRequestLength = 64 * 1024;

// Sent by both sides first: which protocol and who is talking.
struct LinkHello
{
   int protocol = linkProtocolVersion;
   std::string name;            // "Kinetik", or the game's name
   bool acceptsAgents = false;  // from Kinetik: the artist lets AI agents edit through the link
};

// The character changed; a snapshot follows. Enough for games that reload an exported folder.
struct LinkChanged
{
   uint64_t revision = 0;
};

// A file of the snapshot, its bytes as they would be on disk.
struct LinkFile
{
   std::string name;
   std::string bytes;
};

// The whole character as a Spine runtime loads it: skeleton JSON, atlas text and page images.
struct LinkSnapshot
{
   uint64_t revision = 0;
   std::string name;  // the skeleton's name: files are <name>.json, <name>.atlas, <name>.png
   std::string skeleton;
   std::string atlas;
   std::vector<LinkFile> pages;
};

// What the editor shows: the animation, the frame and whether it plays, to scrub the game along.
struct LinkPlayback
{
   std::string animation;  // empty: the setup pose
   int frame = 0;
   double seconds = 0;  // the frame's time in the animation
   bool isPlaying = false;

   friend bool operator==(const LinkPlayback&, const LinkPlayback&) = default;
};

// Sent by a game: show and play this animation in the editor.
struct LinkPlayRequest
{
   std::string animation;
};

// Sent by an AI agent's server (kinetik_mcp): run one of the agent tools in the editor. The
// arguments and the result are JSON text, as the Model Context Protocol's tools/call has them.
struct LinkToolCall
{
   uint64_t id = 0;
   std::string name;
   std::string arguments;
};

// Kinetik's answer to a tool call with the same id.
struct LinkToolResult
{
   uint64_t id = 0;
   std::string result;
};

using LinkMessage = std::variant<LinkHello, LinkChanged, LinkSnapshot, LinkPlayback, LinkPlayRequest, LinkToolCall, LinkToolResult>;

// One message as a line of the protocol, ending in a newline.
std::string encodeLinkMessage(const LinkMessage& message);

// The message in one line, or nothing for a line that is no message this version knows.
std::optional<LinkMessage> decodeLinkMessage(std::string_view line);

std::string encodeBase64(std::string_view bytes);
std::optional<std::string> decodeBase64(std::string_view text);

// Collects received bytes and hands out complete lines.
class LineReader
{
public:
   // Lines longer than `maxLineLength` are dropped, so a misbehaving peer cannot fill the memory.
   explicit LineReader(size_t maxLineLength) : _maxLineLength(maxLineLength)
   {
   }

   std::string& buffer()
   {
      return _buffer;
   }

   // The next complete line without its newline, or nothing until one has arrived.
   std::optional<std::string> nextLine();

private:
   size_t _maxLineLength;
   std::string _buffer;
   bool _isSkippingLongLine = false;
};
