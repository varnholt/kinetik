#include "editor/file_dialog.h"

#include <algorithm>
#include <string>

#ifdef _WIN32
// windows.h must come first: the other Windows headers rely on its definitions
#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>

#include <cwchar>
#elif !defined(__EMSCRIPTEN__)
#include <spawn.h>
#include <sys/wait.h>

#include <cstdlib>

#include <portable-file-dialogs.h>

extern char** environ;
#endif

namespace
{
// One kind of file in a dialog: what it says, and the patterns it matches, separated by spaces.
struct FileFilter
{
   const char* description;
   const char* patterns;
};

constexpr FileFilter allFiles{"All files", "*"};

// unused in the browser, which has no dialogs
[[maybe_unused]] std::vector<FileFilter> filtersFor(FileChoice choice)
{
   switch (choice)
   {
      case FileChoice::ProjectOrDrawing:
         return {
            {"Projects, Spine skeletons and layered drawings (*.json, *.skel, *.psd, *.aseprite)", "*.json *.skel *.psd *.aseprite *.ase"},
            allFiles
         };
      case FileChoice::LayeredDrawing:
         return {{"Photoshop and Aseprite files (*.psd, *.aseprite)", "*.psd *.aseprite *.ase"}, allFiles};
      case FileChoice::PartImages:
         return {{"PNG images (*.png)", "*.png"}};
      case FileChoice::Skeleton:
         return {{"Spine skeleton (*.json)", "*.json"}, {"Spine binary skeleton (*.skel)", "*.skel"}};
      case FileChoice::CopyFolder:
         return {{"A new folder for the copy", "*."}};
      case FileChoice::CharacterPicture:
         return {{"Character pictures (*.png, *.psd, *.aseprite)", "*.png *.psd *.aseprite *.ase"}, allFiles};
      case FileChoice::Video:
         return {{"Videos (*.mp4, *.mov, *.m4v, *.avi, *.wmv, *.mkv, *.webm)", "*.mp4 *.mov *.m4v *.avi *.wmv *.mkv *.webm"}, allFiles};
   }
   return {allFiles};
}

constexpr const char* copyFolderTitle = "Name a new folder for your copy of the example";
}  // namespace

#ifdef _WIN32
namespace
{
// The filters in the form of the Windows dialogs: description and patterns, each ended by a null
// character; the string's own terminator ends the list.
std::wstring windowsFilter(FileChoice choice)
{
   std::wstring filter;
   for (const FileFilter& f : filtersFor(choice))
   {
      const std::string description = f.description;
      std::string patterns = f.patterns;
      std::ranges::replace(patterns, ' ', ';');
      filter.append(description.begin(), description.end());
      filter.push_back(L'\0');
      filter.append(patterns.begin(), patterns.end());
      filter.push_back(L'\0');
   }
   return filter;
}

constexpr DWORD multiSelectBufferLength = 64 * 1024;  // wide characters: room for many file names

// The files picked in a multi-select dialog: one path, or a folder followed by file names.
std::vector<std::filesystem::path> pickedFiles(const wchar_t* buffer)
{
   const std::filesystem::path first(buffer);
   std::vector<std::filesystem::path> files;
   for (const wchar_t* name = buffer + first.native().size() + 1; *name != 0; name += std::wcslen(name) + 1)
   {
      files.push_back(first / name);
   }
   return files.empty() ? std::vector<std::filesystem::path>{first} : files;
}
}  // namespace

bool hasNativeFileDialog()
{
   return true;
}

std::optional<std::filesystem::path> askForFileToOpen(FileChoice choice)
{
   wchar_t file[MAX_PATH] = {};
   const std::wstring filter = windowsFilter(choice);
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filter.c_str();
   ofn.lpstrFile = file;
   ofn.nMaxFile = MAX_PATH;
   ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
   if (!GetOpenFileNameW(&ofn))
   {
      return std::nullopt;
   }
   return std::filesystem::path(file);
}

std::vector<std::filesystem::path> askForFilesToOpen(FileChoice choice)
{
   std::vector<wchar_t> buffer(multiSelectBufferLength, 0);
   const std::wstring filter = windowsFilter(choice);
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filter.c_str();
   ofn.lpstrFile = buffer.data();
   ofn.nMaxFile = multiSelectBufferLength;
   ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
   if (!GetOpenFileNameW(&ofn))
   {
      return {};
   }
   return pickedFiles(buffer.data());
}

std::optional<std::filesystem::path> askForFileToSave(FileChoice choice, const std::wstring& suggestedName)
{
   wchar_t file[MAX_PATH] = {};
   suggestedName.copy(file, MAX_PATH - 1);
   const std::wstring filter = windowsFilter(choice);
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filter.c_str();
   ofn.lpstrFile = file;
   ofn.nMaxFile = MAX_PATH;
   ofn.lpstrDefExt = (choice == FileChoice::Skeleton) ? L"json" : nullptr;
   const std::string title = copyFolderTitle;
   const std::wstring wideTitle(title.begin(), title.end());
   ofn.lpstrTitle = (choice == FileChoice::CopyFolder) ? wideTitle.c_str() : nullptr;
   ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
   if (!GetSaveFileNameW(&ofn))
   {
      return std::nullopt;
   }
   return std::filesystem::path(file);
}

bool canShowFolder()
{
   return true;
}

void showFolder(const std::filesystem::path& folder)
{
   ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#elif defined(__EMSCRIPTEN__)
// A browser page has no system dialogs and no file manager: the editor asks for paths in its own
// popup, which reach the files of the page (the examples).
bool hasNativeFileDialog()
{
   return false;
}

std::optional<std::filesystem::path> askForFileToOpen(FileChoice)
{
   return std::nullopt;
}

std::vector<std::filesystem::path> askForFilesToOpen(FileChoice)
{
   return {};
}

std::optional<std::filesystem::path> askForFileToSave(FileChoice, const std::wstring&)
{
   return std::nullopt;
}

bool canShowFolder()
{
   return false;
}

void showFolder(const std::filesystem::path&)
{
}
#else
namespace
{
// The filters in the form of portable-file-dialogs: description, patterns, description, ...
std::vector<std::string> dialogFilters(FileChoice choice)
{
   std::vector<std::string> filters;
   for (const FileFilter& f : filtersFor(choice))
   {
      filters.emplace_back(f.description);
      filters.emplace_back(f.patterns);
   }
   return filters;
}

// The program that opens a folder in the file manager.
#ifdef __APPLE__
constexpr const char* folderOpener = "open";
#else
constexpr const char* folderOpener = "xdg-open";
#endif

bool isOnPath(const std::string& program)
{
   const char* path = std::getenv("PATH");
   if (path == nullptr)
   {
      return false;
   }
   const std::string folders = path;
   for (size_t start = 0; start <= folders.size();)
   {
      const size_t end = std::min(folders.find(':', start), folders.size());
      const std::string folder = folders.substr(start, end - start);
      std::error_code error;
      if (!folder.empty() && std::filesystem::exists(std::filesystem::path(folder) / program, error))
      {
         return true;
      }
      start = end + 1;
   }
   return false;
}
}  // namespace

// Linux needs zenity, kdialog or a relative of them for the dialogs; macOS always has them.
bool hasNativeFileDialog()
{
   static const bool isAvailable = pfd::settings::available();
   return isAvailable;
}

std::optional<std::filesystem::path> askForFileToOpen(FileChoice choice)
{
   const std::vector<std::string> picked = pfd::open_file("Open", "", dialogFilters(choice)).result();
   if (picked.empty())
   {
      return std::nullopt;
   }
   return std::filesystem::path(picked.front());
}

std::vector<std::filesystem::path> askForFilesToOpen(FileChoice choice)
{
   const std::vector<std::string> picked = pfd::open_file("Open", "", dialogFilters(choice), pfd::opt::multiselect).result();
   return {picked.begin(), picked.end()};
}

std::optional<std::filesystem::path> askForFileToSave(FileChoice choice, const std::wstring& suggestedName)
{
   const char* title = (choice == FileChoice::CopyFolder) ? copyFolderTitle : "Save as";
   const std::string picked = pfd::save_file(title, std::filesystem::path(suggestedName).string(), dialogFilters(choice)).result();
   if (picked.empty())
   {
      return std::nullopt;
   }
   std::filesystem::path file(picked);
   if ((choice == FileChoice::Skeleton) && !file.has_extension())
   {
      file += ".json";
   }
   return file;
}

bool canShowFolder()
{
   static const bool isAvailable = isOnPath(folderOpener);
   return isAvailable;
}

// The shell starts the opener in the background and ends at once, so the editor neither waits
// for the file manager nor leaves a finished child process behind. The folder goes in as an
// argument, so no characters in its name need quoting.
void showFolder(const std::filesystem::path& folder)
{
   const std::string script = std::string(folderOpener) + " \"$1\" >/dev/null 2>&1 &";
   const std::string folderName = folder.string();
   std::vector<char*> arguments{
      const_cast<char*>("sh"),
      const_cast<char*>("-c"),
      const_cast<char*>(script.c_str()),
      const_cast<char*>("sh"),
      const_cast<char*>(folderName.c_str()),
      nullptr
   };
   pid_t shell = 0;
   if (posix_spawn(&shell, "/bin/sh", nullptr, nullptr, arguments.data(), environ) == 0)
   {
      waitpid(shell, nullptr, 0);
   }
}
#endif
