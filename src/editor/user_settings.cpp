#include "editor/user_settings.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace
{
// Before the recent files moved into the settings, they were a list of their own, one per line.
constexpr const char* oldRecentFilesName = "kinetik_recent.txt";
#ifndef __EMSCRIPTEN__
constexpr const char* settingsFileName = "kinetik_settings.json";
#else
// The page's files live in memory and are gone after a reload; the browser's storage is not.
EM_JS(char*, readStoredSettings, (), {
   const text = window.localStorage.getItem('kinetik_settings');
   return text ? stringToNewUTF8(text) : 0;
});

// When the storage is turned off or full, the settings last until the page closes. No comments
// and no === in these scripts: EM_JS puts them on one line, and clang-format splits ===.
EM_JS(void, storeSettings, (const char* text), {
   try
   {
      window.localStorage.setItem('kinetik_settings', UTF8ToString(text));
   }
   catch (error)
   {
   }
});
#endif

std::string readSettingsText(const std::filesystem::path& folder)
{
#ifdef __EMSCRIPTEN__
   (void)folder;
   char* stored = readStoredSettings();
   if (stored == nullptr)
   {
      return {};
   }
   std::string text = stored;
   free(stored);
   return text;
#else
   std::ifstream in(folder / settingsFileName);
   std::stringstream text;
   text << in.rdbuf();
   return text.str();
#endif
}

void writeSettingsText(const std::string& text, const std::filesystem::path& folder)
{
#ifdef __EMSCRIPTEN__
   (void)folder;
   storeSettings(text.c_str());
#else
   std::ofstream(folder / settingsFileName) << text;
#endif
}

// A string member, empty when missing or of another kind.
std::string stringMember(const nlohmann::json& json, const char* name)
{
   const auto it = json.find(name);
   return ((it != json.end()) && it->is_string()) ? it->get<std::string>() : std::string();
}

Appearance readAppearance(const nlohmann::json& json)
{
   Appearance appearance;
   if (!json.is_object())
   {
      return appearance;
   }
   if (const auto theme = parseThemeName(stringMember(json, "theme")))
   {
      appearance.theme = *theme;
   }
   if (const auto size = json.find("text_size"); (size != json.end()) && size->is_number())
   {
      appearance.textSize = clampTextSize(size->get<float>());
   }
   if (const auto accent = parseAccent(stringMember(json, "accent")))
   {
      appearance.accent = *accent;
   }
   return appearance;
}

std::vector<std::string> readOldRecentFiles(const std::filesystem::path& folder)
{
   std::vector<std::string> files;
   std::ifstream in(folder / oldRecentFilesName);
   for (std::string line; std::getline(in, line);)
   {
      if (!line.empty())
      {
         files.push_back(line);
      }
   }
   return files;
}

std::vector<std::string> readRecentFiles(const nlohmann::json& json)
{
   std::vector<std::string> files;
   for (const auto& file : json)
   {
      if (file.is_string())
      {
         files.push_back(file.get<std::string>());
      }
   }
   return files;
}

nlohmann::json appearanceJson(const Appearance& appearance)
{
   return {
      {"theme", themeName(appearance.theme)},
      {"text_size", appearance.textSize},
      {"accent", accentHex(appearance.accent)},
   };
}
}  // namespace

UserSettings loadUserSettings(const std::filesystem::path& folder)
{
   UserSettings settings;
   const auto json = nlohmann::json::parse(readSettingsText(folder), nullptr, false);
   if (!json.is_object() || !json.contains("recent_files"))
   {
      settings.recentFiles = readOldRecentFiles(folder);
   }
   if (!json.is_object())
   {
      return settings;
   }
   settings.appearance = readAppearance(json.value("appearance", nlohmann::json::object()));
   const auto link = json.value("live_link", nlohmann::json::object());
   if (link.is_object())
   {
      const auto port = link.value("port", static_cast<int>(settings.link.port));
      if ((port > 0) && (port <= static_cast<int>(UINT16_MAX)))
      {
         settings.link.port = static_cast<uint16_t>(port);
      }
      settings.link.isOpenToNetwork = link.value("open_to_network", settings.link.isOpenToNetwork);
      settings.link.acceptsAgents = link.value("agents", settings.link.acceptsAgents);
   }
   const auto sound = json.value("sound", nlohmann::json::object());
   if (sound.is_object())
   {
      settings.sound.volume = std::clamp(sound.value("volume", settings.sound.volume), 0.0f, 1.0f);
      settings.sound.isMuted = sound.value("muted", settings.sound.isMuted);
   }
   const auto disabled = json.value("disabled_plugins", nlohmann::json::array());
   for (const auto& name : disabled)
   {
      if (name.is_string())
      {
         settings.disabledPlugins.insert(name.get<std::string>());
      }
   }
   if (const auto recent = json.find("recent_files"); (recent != json.end()) && recent->is_array())
   {
      settings.recentFiles = readRecentFiles(*recent);
   }
   return settings;
}

void saveUserSettings(const UserSettings& settings, const std::filesystem::path& folder)
{
   const nlohmann::json json = {
      {"appearance", appearanceJson(settings.appearance)},
      {"live_link",
       {{"port", settings.link.port}, {"open_to_network", settings.link.isOpenToNetwork}, {"agents", settings.link.acceptsAgents}}},
      {"sound", {{"volume", settings.sound.volume}, {"muted", settings.sound.isMuted}}},
      {"disabled_plugins", settings.disabledPlugins},
      {"recent_files", settings.recentFiles},
   };
   writeSettingsText(json.dump(3) + '\n', folder);
}
