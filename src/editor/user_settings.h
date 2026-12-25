#pragma once

#include <filesystem>
#include <set>
#include <string>

#include "editor/appearance.h"
#include "link/live_link_server.h"

// What the editor remembers between sessions besides the recent files and the window layout:
// how it looks, the live link's port and reach, and the plugins the artist turned off. In the
// browser page they are kept in the browser's storage, so they survive a reload.
struct UserSettings
{
   Appearance appearance;
   LinkSettings link;
   std::set<std::string> disabledPlugins;  // by plugin name
};

// The settings saved in `folder`; defaults for what is missing or unreadable.
UserSettings loadUserSettings(const std::filesystem::path& folder);
void saveUserSettings(const UserSettings& settings, const std::filesystem::path& folder);
