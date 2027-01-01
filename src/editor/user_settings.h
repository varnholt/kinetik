#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "editor/appearance.h"
#include "link/live_link_server.h"

// How loud the editor plays the sounds of events.
struct SoundSettings
{
   float volume = 0.8f;  // 0 to 1
   bool isMuted = false;

   bool operator==(const SoundSettings&) const = default;
};

// What the editor remembers between sessions besides the window layout: how it looks, the live
// link's port and reach, the plugins the artist turned off, and the recent files. In the browser
// page they are kept in the browser's storage, so they survive a reload.
struct UserSettings
{
   Appearance appearance;
   LinkSettings link;
   SoundSettings sound;
   std::set<std::string> disabledPlugins;  // by plugin name
   std::vector<std::string> recentFiles;   // the latest first
};

// The settings saved in `folder`; defaults for what is missing or unreadable.
UserSettings loadUserSettings(const std::filesystem::path& folder);
void saveUserSettings(const UserSettings& settings, const std::filesystem::path& folder);
