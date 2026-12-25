#include "editor/system_theme.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#endif

#if defined(_WIN32)

bool isSystemThemeDark()
{
   // Windows keeps "choose your app mode" here: 0 means dark.
   DWORD isLight = 0;
   DWORD size = sizeof(isLight);
   const LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme",
      RRF_RT_REG_DWORD,
      nullptr,
      &isLight,
      &size
   );
   return (status != ERROR_SUCCESS) || (isLight == 0);
}

#elif defined(__EMSCRIPTEN__)

EM_JS(int, prefersLightScheme, (), { return window.matchMedia('(prefers-color-scheme: light)').matches ? 1 : 0; });

bool isSystemThemeDark()
{
   return prefersLightScheme() == 0;
}

#else

namespace
{
// What a short shell command prints, empty when it fails.
std::string outputOf(const char* command)
{
   std::string output;
   FILE* pipe = popen(command, "r");
   if (pipe == nullptr)
   {
      return output;
   }
   std::array<char, 128> buffer{};
   while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr)
   {
      output += buffer.data();
   }
   pclose(pipe);
   return output;
}
}  // namespace

bool isSystemThemeDark()
{
#if defined(__APPLE__)
   // Only set when the Mac is in dark mode.
   return outputOf("defaults read -g AppleInterfaceStyle 2>/dev/null").find("Dark") != std::string::npos;
#else
   // GNOME and the desktops that share its settings; others say it through the GTK theme's name.
   const std::string scheme = outputOf("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null");
   if (scheme.find("prefer-light") != std::string::npos)
   {
      return false;
   }
   if (scheme.find("prefer-dark") != std::string::npos)
   {
      return true;
   }
   const char* gtkTheme = std::getenv("GTK_THEME");
   const std::string themeName =
      (gtkTheme != nullptr) ? gtkTheme : outputOf("gsettings get org.gnome.desktop.interface gtk-theme 2>/dev/null");
   if (themeName.empty())
   {
      return true;
   }
   return (themeName.find("dark") != std::string::npos) || (themeName.find("Dark") != std::string::npos);
#endif
}

#endif
