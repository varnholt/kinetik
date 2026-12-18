#include "editor/user_settings.h"

#include <fstream>

#include <nlohmann/json.hpp>

namespace
{
constexpr const char* settingsFileName = "kinetik_settings.json";
}  // namespace

UserSettings loadUserSettings(const std::filesystem::path& folder)
{
   UserSettings settings;
   std::ifstream in(folder / settingsFileName);
   if (!in)
   {
      return settings;
   }
   const auto json = nlohmann::json::parse(in, nullptr, false);
   if (!json.is_object())
   {
      return settings;
   }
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
   const auto disabled = json.value("disabled_plugins", nlohmann::json::array());
   for (const auto& name : disabled)
   {
      if (name.is_string())
      {
         settings.disabledPlugins.insert(name.get<std::string>());
      }
   }
   return settings;
}

void saveUserSettings(const UserSettings& settings, const std::filesystem::path& folder)
{
   const nlohmann::json json = {
      {"live_link",
       {{"port", settings.link.port}, {"open_to_network", settings.link.isOpenToNetwork}, {"agents", settings.link.acceptsAgents}}},
      {"disabled_plugins", settings.disabledPlugins},
   };
   std::ofstream(folder / settingsFileName) << json.dump(3) << '\n';
}
