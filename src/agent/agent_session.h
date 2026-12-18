#pragma once

#include <cstdint>
#include <string>

#include "agent/agent_tools.h"
#include "agent/editor_link.h"

// The tools as kinetik_mcp offers them. They run in the Kinetik editor the artist has open when
// it lets agents edit (the artist sees every change at once), else in kinetik_mcp's own
// windowless editor. The first call looks for an open editor; use_open_editor switches later.
class AgentSession : public ToolHost
{
public:
   AgentSession(AgentTools& ownEditor, uint16_t editorPort) : _ownEditor(ownEditor), _editorPort(editorPort)
   {
   }

   Json describeTools() override;
   Json callTool(const std::string& name, const Json& arguments) override;

private:
   Json switchEditor(const Json& arguments);
   // Connects to an open editor once, before the first call; says so when it did.
   std::string lookForOpenEditor();
   Json callInOpenEditor(const std::string& name, const Json& arguments);

   AgentTools& _ownEditor;
   EditorLink _openEditor;
   uint16_t _editorPort;
   bool _hasLookedForEditor = false;
};
