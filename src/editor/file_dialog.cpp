#include "editor/file_dialog.h"

#ifdef _WIN32
// windows.h must come first: the other Windows headers rely on its definitions
#include <windows.h>

#include <commdlg.h>

#include <cwchar>
#include <string>
#endif

#ifdef _WIN32
namespace
{
const wchar_t* filterFor(FileChoice choice)
{
   switch (choice)
   {
      case FileChoice::ProjectOrDrawing:
         return L"Projects, Spine skeletons and layered drawings (*.json, *.skel, *.psd, "
                L"*.aseprite)\0*.json;*.skel;*.psd;*.aseprite;*.ase\0"
                L"All files\0*.*\0";
      case FileChoice::LayeredDrawing:
         return L"Photoshop and Aseprite files (*.psd, *.aseprite)\0*.psd;*.aseprite;*.ase\0All files\0*.*\0";
      case FileChoice::PartImages:
         return L"PNG images (*.png)\0*.png\0";
      case FileChoice::Skeleton:
         return L"Spine skeleton (*.json)\0*.json\0Spine binary skeleton (*.skel)\0*.skel\0";
      case FileChoice::CopyFolder:
         return L"A new folder for the copy\0*.\0";
      case FileChoice::CharacterPicture:
         return L"Character pictures (*.png, *.psd, *.aseprite)\0*.png;*.psd;*.aseprite;*.ase\0All files\0*.*\0";
      case FileChoice::Video:
         return L"Videos (*.mp4, *.mov, *.m4v, *.avi, *.wmv, *.mkv, *.webm)\0*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv;*.webm\0All files\0*.*\0";
   }
   return L"All files\0*.*\0";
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
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filterFor(choice);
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
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filterFor(choice);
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
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = filterFor(choice);
   ofn.lpstrFile = file;
   ofn.nMaxFile = MAX_PATH;
   ofn.lpstrDefExt = (choice == FileChoice::Skeleton) ? L"json" : nullptr;
   ofn.lpstrTitle = (choice == FileChoice::CopyFolder) ? L"Name a new folder for your copy of the example" : nullptr;
   ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
   if (!GetSaveFileNameW(&ofn))
   {
      return std::nullopt;
   }
   return std::filesystem::path(file);
}
#else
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
#endif
