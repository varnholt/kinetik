#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "editor/panel.h"
#include "link/live_link_server.h"

// The live link: running games get the character after every edit and follow the animation shown
// (link/PROTOCOL.md). Off until the artist turns it on in the status bar.
class LiveLinkPanel : public Panel
{
public:
   const char* title() const override
   {
      return "Live link";
   }

   bool needsProject() const override
   {
      return false;
   }

   // Keeps the link going each frame; the panel has no window of its own.
   void draw(Editor& editor) override;

   bool isOn() const
   {
      return _server.isRunning();
   }

   // Turns the link on or off; the status bar shows why when it cannot start.
   void setOn(Editor& editor, bool isOn);

   const LiveLinkServer& server() const
   {
      return _server;
   }

   // The port and reach, remembered in the user settings; used the next time the link starts.
   static void setSettings(Editor& editor, const LinkSettings& settings);

   // Sends the character once edits have settled, the playback when it changes, and plays what
   // games ask for. Needs no window, so tests can run it.
   void update(Editor& editor);

   // The status bar's live link button and its popup.
   void drawStatusButton(Editor& editor);

   // The port, the reach and whether AI agents may edit; shared by the popup and Preferences.
   void drawSettings(Editor& editor) const;

private:
   void publishSnapshotWhenSettled(Editor& editor);
   void publishPlayback(Editor& editor);
   void playRequested(Editor& editor, const LinkPlayRequest& request);
   // Runs a tool an AI agent asked for, if the artist lets agents edit, and sends the result back.
   void runAgentTool(Editor& editor, const LinkToolRequest& request);
   void drawPopup(Editor& editor);

   LiveLinkServer _server;
   uint64_t _seenRevision = 0;
   uint64_t _sentRevision = 0;
   std::chrono::steady_clock::time_point _changeTime;
   std::optional<LinkPlayback> _sentPlayback;
};
