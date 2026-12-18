#include "agent/agent_session.h"

#include "agent/agent_arguments.h"

namespace
{
constexpr const char* switchToolName = "use_open_editor";
// Started with this port, kinetik_mcp does not look for an open editor by itself.
constexpr uint16_t noEditorPort = 0;

// `result` with a note in front of what it says.
Json withNote(Json result, const std::string& note)
{
   if (!note.empty())
   {
      result["content"].insert(result["content"].begin(), Json{{"type", "text"}, {"text", note}});
   }
   return result;
}
}  // namespace

Json AgentSession::describeTools()
{
   Json tools = _ownEditor.describeTools();
   tools.push_back(
      {{"name", switchToolName},
       {"description",
        "Works in the Kinetik editor the artist has open, so they see every change at once and can undo it there. The editor "
        "must have its live link on with 'Let AI agents edit' ticked (status bar, Live link). With on: false, works in a "
        "windowless editor of its own again. The first tool call already looks for an open editor."},
       {"inputSchema",
        objectSchema(
           {{"on", booleanProperty("Optional: true (default) for the open editor, false for the windowless one")},
            {"port", integerProperty("Optional: the editor's live link port, if the artist changed it")}}
        )}}
   );
   return tools;
}

Json AgentSession::callTool(const std::string& name, const Json& arguments)
{
   if (name == switchToolName)
   {
      _hasLookedForEditor = true;
      return switchEditor(arguments);
   }
   const std::string note = lookForOpenEditor();
   if (_openEditor.isConnected())
   {
      return withNote(callInOpenEditor(name, arguments), note);
   }
   return _ownEditor.callTool(name, arguments);
}

Json AgentSession::switchEditor(const Json& arguments)
{
   if (!arguments.value("on", true))
   {
      _openEditor.disconnect();
      return textResult("Working in the windowless editor now; it still has the character it had before.");
   }
   _editorPort = static_cast<uint16_t>(arguments.value("port", static_cast<int>(_editorPort)));
   std::string error;
   if (!_openEditor.connect(_editorPort, error))
   {
      return errorResult(error);
   }
   return textResult("Working in the open Kinetik editor now: the artist sees every change. describe_project shows what is open there.");
}

std::string AgentSession::lookForOpenEditor()
{
   if (_hasLookedForEditor || (_editorPort == noEditorPort))
   {
      return {};
   }
   _hasLookedForEditor = true;
   std::string ignored;
   if (!_openEditor.connect(_editorPort, ignored))
   {
      return {};
   }
   return "Kinetik is open and lets AI agents edit: this and the next calls change the character there, where the artist sees "
          "them. use_open_editor with on: false works without it.";
}

Json AgentSession::callInOpenEditor(const std::string& name, const Json& arguments)
{
   if (const auto result = _openEditor.callTool(name, arguments))
   {
      return *result;
   }
   return errorResult(
      "The open Kinetik editor went away. The next calls go to the windowless editor, which has its own character: open the "
      "project again there, or start Kinetik again and call use_open_editor."
   );
}
