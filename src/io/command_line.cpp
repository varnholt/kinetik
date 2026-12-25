#include "io/command_line.h"

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>

#include <filesystem>
#endif

std::vector<std::string> commandLineArguments(int argc, char** argv)
{
#ifdef _WIN32
   int count = 0;
   if (LPWSTR* const wide = CommandLineToArgvW(GetCommandLineW(), &count))
   {
      std::vector<std::string> arguments;
      for (int i = 0; i < count; ++i)
      {
         const std::u8string text = std::filesystem::path(wide[i]).u8string();
         arguments.emplace_back(text.begin(), text.end());
      }
      LocalFree(wide);
      return arguments;
   }
#endif
   return std::vector<std::string>(argv, argv + argc);
}
