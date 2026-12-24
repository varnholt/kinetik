#include "io/executable_folder.h"

#include <string>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

#include <cstdint>
#endif

std::filesystem::path executableFolder()
{
#if defined(_WIN32)
   std::wstring path(MAX_PATH, L'\0');
   for (;;)
   {
      const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
      if (length < path.size())
      {
         path.resize(length);
         break;
      }
      path.resize(path.size() * 2);
   }
   return std::filesystem::path(path).parent_path();
#elif defined(__EMSCRIPTEN__)
   // a browser page has no program file: its files (the examples) are placed at the root
   return "/";
#elif defined(__APPLE__)
   uint32_t size = 0;
   _NSGetExecutablePath(nullptr, &size);
   std::string path(size, '\0');
   _NSGetExecutablePath(path.data(), &size);
   return std::filesystem::weakly_canonical(std::filesystem::path(path.c_str())).parent_path();
#else
   std::error_code error;
   const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error);
   return error ? std::filesystem::current_path() : path.parent_path();
#endif
}
