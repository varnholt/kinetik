#pragma once

#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

class Editor;

// What an AI agent can do with Kinetik: open and save characters, build the rig, set keys, run
// the editor's commands and look at the result. Every tool works on an Editor, so each change
// goes through the same undoable edits as the artist's, and shows up wherever that editor shows.
//
// Arguments and results are the JSON of the Model Context Protocol's tools: a result holds
// `content` (text, or a PNG picture) and `isError`.

using Json = nlohmann::json;

// A tool's arguments do not fit what is open; the agent gets the message.
struct ToolError : std::runtime_error
{
   using std::runtime_error::runtime_error;
};

// Where tool calls go: an editor's agent tools here, or an editor elsewhere that runs them.
class ToolHost
{
public:
   virtual ~ToolHost() = default;
   // Every tool with its description and the JSON schema of its arguments, as tools/list lists them.
   virtual Json describeTools() = 0;
   // Runs a tool; a result with `isError` set when it is unknown or its arguments do not fit.
   virtual Json callTool(const std::string& name, const Json& arguments) = 0;
};

struct ToolInfo
{
   std::string name;
   std::string description;
   Json inputSchema;
};

class AgentTools : public ToolHost
{
public:
   explicit AgentTools(Editor& editor);

   Json describeTools() override;
   Json callTool(const std::string& name, const Json& arguments) override;

private:
   using Run = std::function<Json(const Json& arguments)>;

   struct Tool
   {
      ToolInfo info;
      Run run;
   };

   void add(ToolInfo info, Run run);
   void addProjectTools();
   void addAnimationTools();
   void addKeyTools();
   void addRigTools();
   void addSliderTools();
   void addMaskTools();  // and sequence pictures
   void addCommandTools();
   void addLookTools();
   void addMotionTools();

   Editor& _editor;
   std::vector<Tool> _tools;
};

// A result with one text block.
Json textResult(const std::string& text);

// A result for a failed call.
Json errorResult(const std::string& message);
