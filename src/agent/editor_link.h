#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "agent/agent_tools.h"
#include "link/link_protocol.h"
#include "link/tcp_socket.h"

// kinetik_mcp's connection to a Kinetik editor the artist has open: through its live link, the
// editor runs the agent's tool calls itself, so every change shows there at once and can be
// undone there (link/PROTOCOL.md).
class EditorLink
{
public:
   // Connects to the editor listening on `port` of this computer. False, with the reason, when
   // none listens there or the artist has not let agents edit.
   bool connect(uint16_t port, std::string& error);
   void disconnect();

   bool isConnected() const
   {
      return _socket.isOpen();
   }

   // The editor's result of a tool call, or nothing when it went away or did not answer in time.
   std::optional<Json> callTool(const std::string& name, const Json& arguments);

private:
   // Sends a whole line before `deadline`; false (and disconnected) when the editor went away.
   bool send(std::string line, std::chrono::steady_clock::time_point deadline);
   // The next message from the editor, or nothing when the connection closed or time ran out.
   std::optional<LinkMessage> nextMessage(std::chrono::steady_clock::time_point deadline);

   TcpSocket _socket;
   LineReader _incoming{std::string::npos};
   uint64_t _nextCallId = 1;
};
