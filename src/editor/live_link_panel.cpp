#include "editor/live_link_panel.h"

#include <algorithm>
#include <limits>
#include <string>

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include "agent/agent_tools.h"
#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "link/link_snapshot.h"

namespace
{
// Edits come in bursts while a bone is dragged; the games get the character once it rests.
constexpr std::chrono::milliseconds settleTime{250};
constexpr const char* popupId = "##live link";
constexpr float popupWidth = 320;

std::string connectedText(size_t games)
{
   if (games == 0)
   {
      return "Live link: waiting for a game";
   }
   return std::to_string(games) + ((games == 1) ? " game connected" : " games connected");
}
}  // namespace

void LiveLinkPanel::draw(Editor& editor)
{
   update(editor);
}

void LiveLinkPanel::setOn(Editor& editor, bool isOn)
{
   _server.stop();
   _seenRevision = _sentRevision = 0;
   _sentPlayback.reset();
   if (!isOn)
   {
      editor.showStatus("Live link off");
      return;
   }
   if (_server.start(editor.userSettings().link))
   {
      editor.showStatus("Live link on: games connect to port " + std::to_string(_server.port()));
   }
   else
   {
      editor.showError("Live link could not start: " + _server.error());
   }
}

void LiveLinkPanel::setSettings(Editor& editor, const LinkSettings& settings)
{
   if (editor.userSettings().link != settings)
   {
      editor.userSettings().link = settings;
      editor.saveUserSettings();
   }
}

void LiveLinkPanel::update(Editor& editor)
{
   if (!isOn())
   {
      return;
   }
   _server.setAcceptsAgents(editor.userSettings().link.acceptsAgents);
   const LinkRequests requests = _server.poll();
   for (const LinkPlayRequest& request : requests.plays)
   {
      playRequested(editor, request);
   }
   for (const LinkToolRequest& request : requests.tools)
   {
      runAgentTool(editor, request);
   }
   if (editor.hasProject())
   {
      publishSnapshotWhenSettled(editor);
      publishPlayback(editor);
   }
}

void LiveLinkPanel::publishSnapshotWhenSettled(Editor& editor)
{
   const auto now = std::chrono::steady_clock::now();
   if (editor.revision() != _seenRevision)
   {
      _seenRevision = editor.revision();
      _changeTime = now;
   }
   if ((_seenRevision != _sentRevision) && ((now - _changeTime) >= settleTime))
   {
      _server.publishSnapshot(makeLinkSnapshot(editor.project(), _seenRevision));
      _sentRevision = _seenRevision;
   }
}

void LiveLinkPanel::publishPlayback(Editor& editor)
{
   LinkPlayback playback;
   if (const Animation* animation = editor.animation())
   {
      playback.animation = animation->name;
      playback.frame = editor.frame();
      playback.seconds = editor.frame() * animation->frameMilliseconds / millisecondsPerSecond;
      playback.isPlaying = editor.isPlaying();
   }
   if (playback != _sentPlayback)
   {
      _server.publishPlayback(playback);
      _sentPlayback = playback;
   }
}

void LiveLinkPanel::playRequested(Editor& editor, const LinkPlayRequest& request)
{
   if (!editor.hasProject())
   {
      return;
   }
   const auto& animations = editor.project().spine.animations;
   for (size_t i = 0; i < animations.size(); ++i)
   {
      if (animations[i].name == request.animation)
      {
         editor.selectAnimation(static_cast<int>(i));
         editor.togglePlay();
         editor.showStatus("A game asked to play " + request.animation);
         return;
      }
   }
}

void LiveLinkPanel::runAgentTool(Editor& editor, const LinkToolRequest& request)
{
   Json result;
   if (!request.isFromThisComputer)
   {
      result = errorResult("AI agents may edit only from this computer: run kinetik_mcp where Kinetik runs");
   }
   else if (!editor.userSettings().link.acceptsAgents)
   {
      result = errorResult("The artist has not let AI agents edit: tick 'Let AI agents edit' in Kinetik's live link popup");
   }
   else
   {
      result = AgentTools(editor).callTool(request.call.name, Json::parse(request.call.arguments, nullptr, false));
   }
   _server.answerTool(request.client, {request.call.id, result.dump()});
}

void LiveLinkPanel::drawStatusButton(Editor& editor)
{
   const std::string label = isOn() ? connectedText(_server.clientNames().size()) : "Live link off";
   ImGui::PushStyleColor(ImGuiCol_Button, theme::transparent);
   ImGui::PushStyleColor(ImGuiCol_Text, isOn() ? theme::colors().success : theme::colors().textDim);
   if (ImGui::SmallButton((std::string(ICON_FA_TOWER_BROADCAST "  ") + label + "##live link button").c_str()))
   {
      ImGui::OpenPopup(popupId);
   }
   ImGui::PopStyleColor(2);
   ui::tooltip("Show your edits in the running game at once");
   drawPopup(editor);
}

void LiveLinkPanel::drawPopup(Editor& editor)
{
   if (!ImGui::BeginPopup(popupId))
   {
      return;
   }
   ImGui::PushTextWrapPos(theme::px(popupWidth));
   ui::heading("Live link");
   bool isLinkOn = isOn();
   if (ImGui::Checkbox("Send my edits to running games", &isLinkOn))
   {
      setOn(editor, isLinkOn);
   }
   ui::hint("Games with a live link client (Godot, Unity, C++) get the character after every edit and follow the animation you show.");
   drawSettings(editor);
   for (const std::string& name : _server.clientNames())
   {
      ImGui::BulletText("%s", name.c_str());
   }
   ImGui::PopTextWrapPos();
   ImGui::EndPopup();
}

void LiveLinkPanel::drawSettings(Editor& editor) const
{
   LinkSettings settings = editor.userSettings().link;
   int port = settings.port;
   ImGui::BeginDisabled(isOn());
   if (ImGui::InputInt("Port", &port, 0))
   {
      settings.port = static_cast<uint16_t>(std::clamp(port, 1, static_cast<int>(std::numeric_limits<uint16_t>::max())));
   }
   ImGui::Checkbox("Allow games on other computers", &settings.isOpenToNetwork);
   ImGui::EndDisabled();
   if (isOn())
   {
      ui::hint("Turn the live link off to change the port or who may connect.");
   }
   if (settings.isOpenToNetwork)
   {
      ui::hint("Anyone on your network can then connect and read the character.");
   }
   ImGui::Checkbox("Let AI agents edit", &settings.acceptsAgents);
   ui::hint(
      "An AI agent like Claude Code, through kinetik_mcp, changes the character here as you would. Every change can be undone. "
      "Only agents on this computer can edit, also when games on other computers may connect."
   );
   setSettings(editor, settings);
}
