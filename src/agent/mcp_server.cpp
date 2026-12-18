#include "agent/mcp_server.h"

#include <algorithm>
#include <array>

namespace
{
// JSON-RPC 2.0 error codes.
constexpr int parseError = -32700;
constexpr int invalidRequest = -32600;
constexpr int methodNotFound = -32601;
constexpr int invalidParams = -32602;

// Protocol versions this server speaks, newest first; a client asking for another gets the newest.
constexpr std::array<std::string_view, 3> protocolVersions{"2025-06-18", "2025-03-26", "2024-11-05"};

constexpr const char* instructions =
   "Kinetik is a 2D bone-animation tool. Work like an artist: open_project or new_character, add_parts with the part images, "
   "set_pivot on each joint and hang_on to connect parts, make hands and feet with run_command, then new_animation and "
   "set_keys. Call render often and look at the picture. describe_project gives names and positions; every change can be "
   "undone, and save_project writes the files.";

struct RpcError
{
   int code;
   std::string message;
};

Json errorAnswer(const Json& id, const RpcError& error)
{
   return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", error.code}, {"message", error.message}}}};
}

std::string chosenProtocolVersion(const Json& params)
{
   const std::string asked = params.value("protocolVersion", "");
   const bool isKnown = std::ranges::find(protocolVersions, asked) != protocolVersions.end();
   return std::string(isKnown ? std::string_view(asked) : protocolVersions.front());
}
}  // namespace

std::optional<std::string> McpServer::answer(std::string_view line)
{
   const Json message = Json::parse(line, nullptr, false);
   if (message.is_discarded())
   {
      return errorAnswer(nullptr, {parseError, "not JSON"}).dump();
   }
   if (!message.is_object() || !message.contains("method") || !message["method"].is_string())
   {
      return errorAnswer(message.value("id", Json()), {invalidRequest, "not a JSON-RPC request"}).dump();
   }
   if (!message.contains("id"))
   {
      return std::nullopt;  // a notification, like notifications/initialized
   }
   const Json& id = message["id"];
   try
   {
      const Json result = answerRequest(message["method"].get<std::string>(), message.value("params", Json::object()));
      return Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}.dump();
   }
   catch (const RpcError& error)
   {
      return errorAnswer(id, error).dump();
   }
   catch (const Json::exception& error)
   {
      return errorAnswer(id, {invalidParams, error.what()}).dump();
   }
}

Json McpServer::answerRequest(const std::string& method, const Json& params) const
{
   if (method == "initialize")
   {
      return {
         {"protocolVersion", chosenProtocolVersion(params)},
         {"capabilities", {{"tools", {{"listChanged", false}}}}},
         {"serverInfo", {{"name", "kinetik"}, {"version", KINETIK_VERSION}}},
         {"instructions", instructions}
      };
   }
   if (method == "ping")
   {
      return Json::object();
   }
   if (method == "tools/list")
   {
      return {{"tools", _tools.describeTools()}};
   }
   if (method == "tools/call")
   {
      return _tools.callTool(params.at("name").get<std::string>(), params.value("arguments", Json::object()));
   }
   throw RpcError{methodNotFound, "no method " + method};
}
