// kinetik_mcp: lets AI agents (Claude Code and others) build and animate characters with Kinetik,
// over the Model Context Protocol on standard input and output (docs/ai-agents.md).
//
//    kinetik_mcp [--port <live link port>]
//
// Tool calls go to the Kinetik editor the artist has open, when its live link lets AI agents edit,
// else to an editor without a window that runs here. Either way they change the character the
// way the artist's clicks do. --port names the editor's live link port if it is not the default;
// --port 0 never looks for an open editor by itself.

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

#include <imgui.h>

#include "agent/agent_session.h"
#include "agent/agent_tools.h"
#include "agent/mcp_server.h"
#include "editor/editor.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace
{
// The protocol owns standard output: anything else printed there would break it, so the
// program's own standard output goes to standard error from here on. Returns the protocol's.
FILE* takeProtocolOutput()
{
#ifdef _WIN32
   (void)_setmode(_fileno(stdin), _O_BINARY);
   const int protocol = _dup(_fileno(stdout));
   _dup2(_fileno(stderr), _fileno(stdout));
   return _fdopen(protocol, "wb");
#else
   const int protocol = dup(STDOUT_FILENO);
   dup2(STDERR_FILENO, STDOUT_FILENO);
   return fdopen(protocol, "w");
#endif
}

// Recent files and settings of the windowless editor, kept away from the artist's own.
std::filesystem::path settingsFolder()
{
   const std::filesystem::path folder = std::filesystem::temp_directory_path() / "kinetik_mcp";
   std::error_code ignored;
   std::filesystem::create_directories(folder, ignored);
   return folder;
}

// The live link port of the open editor: --port, else the default.
uint16_t editorPort(int argc, char** argv)
{
   for (int i = 1; (i + 1) < argc; ++i)
   {
      if (std::string_view(argv[i]) == "--port")
      {
         return static_cast<uint16_t>(std::stoi(argv[i + 1]));
      }
   }
   return defaultLinkPort;
}

// Answers each line of standard input until it ends.
void serve(McpServer& server, FILE* protocol)
{
   for (std::string line; std::getline(std::cin, line);)
   {
      if (line.ends_with('\r'))
      {
         line.pop_back();
      }
      if (line.empty())
      {
         continue;
      }
      if (const auto answer = server.answer(line))
      {
         std::fputs(answer->c_str(), protocol);
         std::fputc('\n', protocol);
         std::fflush(protocol);
      }
   }
}
}  // namespace

int main(int argc, char** argv)
{
   FILE* protocol = takeProtocolOutput();
   if (protocol == nullptr)
   {
      std::fputs("kinetik_mcp: standard output is not usable\n", stderr);
      return 1;
   }
   // Some editor commands reach into Dear ImGui; without a window they find a context that draws nothing.
   ImGui::CreateContext();
   {
      Editor editor(settingsFolder());
      AgentTools tools(editor);
      AgentSession session(tools, editorPort(argc, argv));
      McpServer server(session);
      serve(server, protocol);
   }
   ImGui::DestroyContext();
   return 0;
}
