#pragma once

#include <filesystem>
#include <set>
#include <string>

#include "link/live_link_server.h"

// What the editor remembers between sessions besides the recent files and the window layout:
// the live link's port and reach, and the plugins the artist turned off.
struct UserSettings
{
   LinkSettings link;
   std::set<std::string> disabledPlugins;  // by plugin name
};

// The settings saved in `folder`; defaults for what is missing or unreadable.
UserSettings loadUserSettings(const std::filesystem::path& folder);
void saveUserSettings(const UserSettings& settings, const std::filesystem::path& folder);
