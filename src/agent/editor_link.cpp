#include "agent/editor_link.h"

#include <algorithm>
#include <thread>
#include <variant>

namespace
{
// Something listening on this computer answers at once; nothing there should not hold the agent up.
constexpr std::chrono::milliseconds connectTimeout{300};
constexpr std::chrono::seconds helloTimeout{2};
// The editor runs tools between its frames; an export of many animations may take a while.
constexpr std::chrono::minutes toolTimeout{2};
constexpr std::chrono::milliseconds sendPause{1};
constexpr const char* clientName = "AI agent (kinetik_mcp)";

std::chrono::milliseconds timeLeft(std::chrono::steady_clock::time_point deadline)
{
   return std::max(
      std::chrono::milliseconds{0}, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now())
   );
}
}  // namespace

bool EditorLink::connect(uint16_t port, std::string& error)
{
   disconnect();
   _socket = TcpSocket::connectLocal(port, connectTimeout, error);
   if (!_socket.isOpen())
   {
      return false;
   }
   const auto deadline = std::chrono::steady_clock::now() + helloTimeout;
   if (!send(encodeLinkMessage(LinkHello{linkProtocolVersion, clientName}), deadline))
   {
      error = "Kinetik did not answer";
      return false;
   }
   while (const auto message = nextMessage(deadline))
   {
      if (const auto* editorHello = std::get_if<LinkHello>(&*message))
      {
         if (editorHello->acceptsAgents)
         {
            return true;
         }
         error = "Kinetik is open, but does not let AI agents edit: tick 'Let AI agents edit' in its live link popup";
         disconnect();
         return false;
      }
   }
   error = "The program on port " + std::to_string(port) + " is not Kinetik";
   disconnect();
   return false;
}

void EditorLink::disconnect()
{
   _socket.close();
   _incoming.buffer().clear();
}

std::optional<Json> EditorLink::callTool(const std::string& name, const Json& arguments)
{
   const uint64_t id = _nextCallId++;
   const auto deadline = std::chrono::steady_clock::now() + toolTimeout;
   std::string call = encodeLinkMessage(LinkToolCall{id, name, arguments.dump()});
   if (call.size() > maxLinkRequestLength)
   {
      return errorResult("the arguments are too long for the open editor: split the call into smaller ones");
   }
   if (!send(std::move(call), deadline))
   {
      return std::nullopt;
   }
   while (const auto message = nextMessage(deadline))
   {
      const auto* answer = std::get_if<LinkToolResult>(&*message);
      if ((answer != nullptr) && (answer->id == id))
      {
         return Json::parse(answer->result, nullptr, false);
      }
   }
   disconnect();
   return std::nullopt;
}

bool EditorLink::send(std::string line, std::chrono::steady_clock::time_point deadline)
{
   while (!line.empty())
   {
      if (!_socket.sendSome(line) || (std::chrono::steady_clock::now() >= deadline))
      {
         disconnect();
         return false;
      }
      if (!line.empty())
      {
         std::this_thread::sleep_for(sendPause);  // the editor reads between its frames
      }
   }
   return true;
}

std::optional<LinkMessage> EditorLink::nextMessage(std::chrono::steady_clock::time_point deadline)
{
   while (isConnected())
   {
      while (const auto line = _incoming.nextLine())
      {
         if (auto message = decodeLinkMessage(*line))
         {
            return message;  // the character's snapshots and the playback are skipped by the callers
         }
      }
      if (!_socket.waitForData(timeLeft(deadline)) || !_socket.receiveInto(_incoming.buffer()))
      {
         return std::nullopt;
      }
   }
   return std::nullopt;
}
