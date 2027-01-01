// AI agents: kinetik_mcp driven over standard input and output as an agent drives it, and agent
// tool calls that reach an open editor through its live link.

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "agent/agent_tools.h"
#include "agent/editor_link.h"
#include "check.h"
#include "core/image.h"
#include "editor/editor.h"
#include "editor/live_link_panel.h"
#include "io/program_pipe.h"
#include "link/link_protocol.h"
#include "link/tcp_socket.h"

namespace
{
using Json = nlohmann::json;

constexpr int partWidth = 40;
constexpr int partHeight = 120;
constexpr Rgba partColor{200, 60, 40, 255};

Json request(int id, const std::string& method, const Json& params)
{
   return {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
}

Json toolCall(int id, const std::string& tool, const Json& arguments)
{
   return request(id, "tools/call", {{"name", tool}, {"arguments", arguments}});
}

// Runs kinetik_mcp with these lines as its input; its answers by request id.
std::map<int, Json> runServer(const std::filesystem::path& folder, const std::vector<Json>& lines)
{
   const auto input = folder / "requests.jsonl";
   {
      std::ofstream out(input, std::ios::binary);
      for (const Json& line : lines)
      {
         out << line.dump() << '\n';
      }
   }
   // --port 0: never an editor the person running the tests has open
   const CommandText command = quoted(KINETIK_MCP_FILE) + commandText(" --port 0 < ") + quoted(input);
   std::map<int, Json> answers;
   std::istringstream output(readAll(command));
   for (std::string line; std::getline(output, line);)
   {
      const Json answer = Json::parse(line, nullptr, false);
      if (answer.is_object() && answer.contains("id"))
      {
         answers[answer["id"].get<int>()] = answer;
      }
   }
   return answers;
}

// The picture a render answer holds, or an empty image.
Image renderedPicture(const Json& answer, const std::filesystem::path& file)
{
   for (const Json& content : answer["result"].value("content", Json::array()))
   {
      if (content.value("type", "") == "image")
      {
         std::ofstream(file, std::ios::binary) << decodeBase64(content.value("data", "")).value_or("");
         return loadPng(file).value_or(Image{});
      }
   }
   return {};
}

bool isOk(const Json& answer)
{
   return answer.contains("result") && !answer["result"].value("isError", true);
}

void testMcpOverStdio(const Check& check)
{
   const auto folder = emptyTestFolder("mcp");
   Image arm(partWidth, partHeight);
   arm.clear(partColor);
   savePng(arm, folder / "arm.png");
   const auto answers = runServer(
      folder,
      {request(1, "initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()}}),
       {{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}},
       request(2, "tools/list", Json::object()),
       toolCall(3, "new_character", {{"path", (folder / "hero.json").string()}}),
       toolCall(4, "add_parts", {{"images", {(folder / "arm.png").string()}}}),
       toolCall(5, "new_animation", {{"name", "swing"}, {"frames", 8}}),
       toolCall(6, "set_keys", {{"animation", "swing"}, {"keys", {{{"frame", 4}, {"bone", "arm"}, {"rotate", 0}}}}}),
       toolCall(7, "render", {{"animation", "swing"}, {"frame", 0}, {"bones", false}, {"fit", false}}),
       toolCall(8, "render", {{"animation", "swing"}, {"frame", 4}, {"bones", false}, {"fit", false}}),
       toolCall(10, "show_skin", {{"skin", "default"}}),
       toolCall(11, "set_mesh", {{"part", "arm"}, {"bend", true}}),
       toolCall(12, "add_path", {{"parent", "root"}, {"points", {{0, 0}, {100, 50}}}}),
       toolCall(14, "follow_path", {{"bone", "arm"}, {"path", "path"}}),
       toolCall(13, "editor_screenshot", Json::object()),
       toolCall(9, "set_keys", {{"animation", "jump"}, {"keys", {{{"frame", 0}}}}}),
       toolCall(15, "set_mesh_bones", {{"part", "arm"}, {"add", {"root"}}}),
       toolCall(16, "set_mesh_weight", {{"part", "arm"}, {"bone", "root"}, {"weight", 0.5}, {"points", {0, 1}}}),
       toolCall(18, "push_path_point", {{"animation", "swing"}, {"frame", 2}, {"path", "path"}, {"point", 1}, {"to", {100, 90}}}),
       toolCall(19, "list_keys", {{"animation", "swing"}, {"part", "path"}, {"channel", "mesh"}}),
       toolCall(20, "add_mask", {{"bone", "arm"}, {"corners", {{-10, -10}, {10, -10}, {0, 20}}}, {"name", "window"}}),
       toolCall(21, "set_mask", {{"mask", "window"}, {"cuts_to", "arm"}, {"corners", {{0, 0}, {10, 0}}}}),
       toolCall(22, "make_sequence", {{"part", "arm"}}),
       toolCall(17, "copy_animations", {{"from", EXAMPLE_PROJECT_FILE}, {"animations", {"walk"}}})}
   );
   check(answers.size() == 22, "kinetik_mcp answers every request and no notification");
   if (answers.size() != 22)
   {
      return;
   }
   check(answers.at(1)["result"]["serverInfo"].value("name", "") == "kinetik", "it introduces itself as kinetik");
   bool listsKeysAndRender = false;
   for (const Json& tool : answers.at(2)["result"]["tools"])
   {
      listsKeysAndRender = listsKeysAndRender || (tool.value("name", "") == "set_keys");
   }
   check(listsKeysAndRender, "the tools include setting keys");
   check(isOk(answers.at(3)) && std::filesystem::exists(folder / "hero.json"), "a new character is saved where the agent asked");
   check(isOk(answers.at(4)) && isOk(answers.at(5)) && isOk(answers.at(6)), "the agent adds a part, an animation and a key");
   check(isOk(answers.at(10)) && isOk(answers.at(11)) && isOk(answers.at(12)), "skin, mesh and path tools work without a window");
   check(isOk(answers.at(14)), "a bone can follow the path the agent just drew");
   check(isOk(answers.at(15)) && isOk(answers.at(16)), "the agent chooses a mesh's bones and types a weight");
   const std::string pathKeys = isOk(answers.at(19)) ? answers.at(19)["result"]["content"][0].value("text", "") : "";
   check(
      isOk(answers.at(18)) && (pathKeys.find("\"frame\":2") != std::string::npos), "the agent pushes a path point on a frame and keys it"
   );
   check(isOk(answers.at(20)), "the agent adds a mask with its own outline");
   check(!isOk(answers.at(21)) && !isOk(answers.at(22)), "two corners make no mask, and one picture no sequence");
   check(!isOk(answers.at(13)), "a windowless editor cannot capture a screenshot");
   const std::string copied = isOk(answers.at(17)) ? answers.at(17)["result"]["content"][0].value("text", "") : "";
   check(copied.find("\"copied\"") != std::string::npos, "the agent copies another character's walk and reads how its bones matched");
   const Image upright = renderedPicture(answers.at(7), folder / "frame0.png");
   const Image turned = renderedPicture(answers.at(8), folder / "frame4.png");
   check(!upright.isEmpty() && (upright.width == turned.width), "render returns a picture the agent can look at");
   check(upright.pixels != turned.pixels, "the key shows in the picture: the arm turns");
   check(!isOk(answers.at(9)), "a call naming no real animation fails and says why");
}

// An agent starts from a sample character: it lists them and opens a copy it may change.
void testAgentStartsFromExample(const Check& check)
{
   const auto folder = emptyTestFolder("mcp_example");
   const auto shipped = std::filesystem::path(EXAMPLES_FOLDER) / "storm_mage" / "spine" / "storm_mage.kinetik.json";
   const auto shippedTime = std::filesystem::last_write_time(shipped);
   const auto answers = runServer(
      folder,
      {request(1, "initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()}}),
       toolCall(2, "list_examples", Json::object()),
       toolCall(3, "open_example", {{"name", "storm_mage"}, {"folder", (folder / "mine").string()}}),
       toolCall(4, "save_project", Json::object()),
       toolCall(5, "open_example", {{"name", "storm_mage"}, {"folder", (folder / "mine").string()}})}
   );
   if (answers.size() != 5)
   {
      check(false, "kinetik_mcp answers every example request");
      return;
   }
   const std::string listed = answers.at(2)["result"]["content"][0].value("text", "");
   check(isOk(answers.at(2)) && listed.contains("\"storm_mage\""), "the agent sees the examples that ship with Kinetik");
   check(
      isOk(answers.at(3)) && isOk(answers.at(4)) && std::filesystem::exists(folder / "mine" / "spine" / "storm_mage.kinetik.json"),
      "the agent opens and saves a copy of an example in its own folder"
   );
   check(std::filesystem::last_write_time(shipped) == shippedTime, "the example itself stays as it is");
   check(!isOk(answers.at(5)), "a copy never goes into a folder that holds files");
}

// An editor with the live link on, as the artist runs it, pumped beside the test.
class RunningEditor
{
public:
   explicit RunningEditor(bool acceptsAgents) : _editor(emptyTestFolder("agents_editor"))
   {
      _editor.captureWindow = [] { return Image(32, 16); };
      LiveLinkPanel::setSettings(_editor, {0, false, acceptsAgents});
      _editor.liveLinkPanel().setOn(_editor, true);
      _pump = std::thread(
         [this]
         {
            while (_isRunning)
            {
               _editor.liveLinkPanel().update(_editor);
               std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
         }
      );
   }

   ~RunningEditor()
   {
      stop();
   }

   uint16_t port()
   {
      return _editor.liveLinkPanel().server().port();
   }

   // Stops pumping, so the test may look at the editor.
   Editor& stop()
   {
      _isRunning = false;
      if (_pump.joinable())
      {
         _pump.join();
      }
      return _editor;
   }

private:
   Editor _editor;
   std::atomic<bool> _isRunning{true};
   std::thread _pump;
};

// Agent tools save and read files, so only programs on this computer may call them, also when
// the live link lets games on other computers in.
void testOnlyThisComputerMayEdit(const Check& check)
{
   constexpr uint32_t localhost = 0x7f000001;       // 127.0.0.1
   constexpr uint32_t otherLoopback = 0x7f010203;   // 127.1.2.3
   constexpr uint32_t homeNetwork = 0xc0a80114;     // 192.168.1.20
   constexpr uint32_t companyNetwork = 0x0a000001;  // 10.0.0.1
   check(isLoopbackAddress(localhost) && isLoopbackAddress(otherLoopback), "connections from this computer count as local");
   check(!isLoopbackAddress(homeNetwork) && !isLoopbackAddress(companyNetwork), "connections from other computers do not");
}

void testAgentEditsReachOpenEditor(const Check& check)
{
   {
      RunningEditor closed(false);
      EditorLink link;
      std::string error;
      check(!link.connect(closed.port(), error) && !error.empty(), "an editor that does not let agents edit turns them away, saying why");
   }
   RunningEditor open(true);
   EditorLink link;
   std::string error;
   check(link.connect(open.port(), error), "kinetik_mcp connects to an editor that lets agents edit");
   const auto opened = link.callTool("open_project", {{"path", EXAMPLE_PROJECT_FILE}});
   const auto added = link.callTool("new_animation", {{"name", "agent_wave"}, {"frames", 6}});
   check(opened && added && !opened->value("isError", true) && !added->value("isError", true), "the editor runs the agent's tools");
   const auto shot = link.callTool("editor_screenshot", Json::object());
   check(
      shot && !shot->value("isError", true) && shot->at("content").at(1).value("data", "").starts_with("iVBORw0KGgo"),
      "the live editor returns a PNG of its window"
   );
   Editor& editor = open.stop();
   check(
      editor.hasProject() && (editor.animation() != nullptr) && (editor.animation()->name == "agent_wave"),
      "the artist sees the new animation at once"
   );
   check(editor.canUndo() && (editor.nextUndoLabel() == "new animation"), "and can undo it like their own edit");
}

void testAgentChangesAppearance(const Check& check)
{
   const auto folder = emptyTestFolder("agent_appearance");
   {
      Editor editor(folder);
      AgentTools tools(editor);
      const Json changed = tools.callTool("appearance", {{"theme", "light"}, {"text_size", 1.3}, {"accent", "green"}});
      check(!changed.value("isError", true), "an agent changes the editor's look");
      check(
         (editor.appearance().theme == ThemeChoice::Light) && (editor.appearance().accent == *parseAccent("green")),
         "the editor takes the theme and the accent colour"
      );
      const Json wrong = tools.callTool("appearance", {{"theme", "sepia"}});
      check(wrong.value("isError", false) && (editor.appearance().theme == ThemeChoice::Light), "an unknown theme is refused");
      const Json huge = tools.callTool("appearance", {{"text_size", 9}});
      check(!huge.value("isError", true) && (editor.appearance().textSize == largestTextSize), "text sizes stay in range");
   }
   const Editor reopened(folder);
   check(
      (reopened.appearance().theme == ThemeChoice::Light) && (reopened.appearance().textSize == largestTextSize),
      "the look is kept for the next session"
   );
}

void testAgentMakesSlider(const Check& check)
{
   Editor editor(emptyTestFolder("agent_slider"));
   AgentTools tools(editor);
   tools.callTool("open_project", {{"path", EXAMPLE_PROJECT_FILE}});
   const std::string animation = editor.project().spine.animations[0].name;
   const std::string bone = editor.rig().bones[1].name;
   const Json added = tools.callTool("add_slider", {{"animation", animation}, {"bone", bone}, {"from", 0}, {"to", 30}, {"amount", 0.5}});
   check(
      !added.value("isError", true) && (editor.rig().sliders.size() == 1) && editor.rig().sliders[0].isDrivenByBone(),
      "an agent makes a slider that a bone drives"
   );
   const Json refused = tools.callTool("set_slider", {{"slider", animation}, {"frame", 2}});
   check(refused.value("isError", false), "the bone sets its frame, not the agent");
   editor.selectAnimation(1);
   tools.callTool("set_slider", {{"slider", animation}, {"bone", ""}, {"frame", 2}});
   check(editor.animation()->sliders.contains(0) && (editor.pose().sliders[0].frame == 2), "without one the agent keys the frame");
   editor.undo();
   editor.setSliderValue(0, {1, 1});
   editor.dragSlider(0, {3, 1});
   editor.undo();
   check(!editor.animation()->sliders.contains(0), "one drag is one undo step");
   tools.callTool("delete_slider", {{"slider", animation}});
   check(editor.rig().sliders.empty(), "and deletes the slider");
}

void testAgentGivesEventSound(const Check& check)
{
   Editor editor(emptyTestFolder("agent_sound"));
   AgentTools tools(editor);
   tools.callTool("open_project", {{"path", EXAMPLE_PROJECT_FILE}});
   const std::string sound = std::string(TEST_DATA_FOLDER) + "/sounds/blip.ogg";
   const Json early = tools.callTool("set_event_sound", {{"event", "beep"}, {"file", sound}});
   check(early.value("isError", false), "a sound needs an event that exists");
   editor.setEvent(1, "beep", {});
   const Json given = tools.callTool("set_event_sound", {{"event", "beep"}, {"file", sound}});
   const int event = editor.rig().findEvent("beep");
   check(
      !given.value("isError", true) && (editor.rig().events[static_cast<size_t>(event)].audio == "blip.ogg"),
      "an agent gives an event a sound"
   );
   tools.callTool("set_event_sound", {{"event", "beep"}});
   check(editor.rig().events[static_cast<size_t>(event)].audio.empty(), "and takes it away");
}

// Motion from video for agents: the call reads the video and answers in words when it cannot
// make a motion of it, without adding an animation. (A clip with a person in it needs the pose
// model and a real video; the editor's dialog and the retargeting tests cover what follows.)
void testAgentMotionFromVideo(const Check& check)
{
   const auto folder = emptyTestFolder("agent_motion");
   Editor editor(folder);
   editor.openProject(EXAMPLE_PROJECT_FILE);
   AgentTools tools(editor);
   const size_t animations = editor.project().spine.animations.size();
   const auto text = [](const Json& answer) { return answer["content"][0].value("text", ""); };

   const Json missing = tools.callTool("motion_from_video", {{"video", (folder / "nothing.mp4").string()}});
   check(missing.value("isError", false) && text(missing).contains("no file"), "a missing video is named as missing");

   const auto clip = folder / "empty_stage.mp4";
   const std::string make =
      "ffmpeg -v error -y -f lavfi -i color=c=gray:size=160x120:rate=10 -t 1 -pix_fmt yuv420p \"" + clip.string() + "\"";
   if (std::system(make.c_str()) == 0)
   {
      const Json empty = tools.callTool("motion_from_video", {{"video", clip.string()}});
#ifdef KINETIK_HAS_POSE_TRACKING
      check(empty.value("isError", false) && text(empty).contains("no person"), "a video without a person says so");
#else
      check(empty.value("isError", false) && !text(empty).empty(), "without pose tracking the agent learns why");
#endif
      const Json wrongFacing = tools.callTool("motion_from_video", {{"video", clip.string()}, {"facing", "sideways"}});
      check(wrongFacing.value("isError", false), "an unknown facing is refused");
   }
   check(editor.project().spine.animations.size() == animations, "a failed motion adds no animation");
}
}  // namespace

void testAgents(const Check& check)
{
   testAgentChangesAppearance(check);
   testAgentMakesSlider(check);
   testAgentGivesEventSound(check);
   testAgentMotionFromVideo(check);
   testMcpOverStdio(check);
   testAgentStartsFromExample(check);
   testOnlyThisComputerMayEdit(check);
   testAgentEditsReachOpenEditor(check);
}
