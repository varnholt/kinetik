#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "agent/agent_tools.h"

// The Model Context Protocol server side: JSON-RPC 2.0 messages, one per line, as an agent sends
// them over standard input. Answers initialize, ping, tools/list and tools/call.
class McpServer
{
public:
   explicit McpServer(ToolHost& tools) : _tools(tools)
   {
   }

   // The answer to one line, or nothing for a notification, which gets none.
   std::optional<std::string> answer(std::string_view line);

private:
   Json answerRequest(const std::string& method, const Json& params) const;

   ToolHost& _tools;
};
