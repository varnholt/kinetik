#include "editor/file_dialog.h"

#ifdef _WIN32
// windows.h must come first: the other Windows headers rely on its definitions
#include <windows.h>

#include <commdlg.h>
#endif

#ifdef _WIN32
namespace
{
const wchar_t* filterFor(FileChoice choice)
{
   switch (choice)
   {
      case FileChoice::ProjectOrDrawing:
         return L"Projects, Spine skeletons and layered drawings (*.json, *.psd, *.aseprite)\0*.json;*.psd;*.aseprite;*.ase\0"
                L"All files\0*.*\0";
      case FileChoice::LayeredDrawing:
         return L"Photoshop and Aseprite files (*.psd, *.aseprite)\0*.psd;*.aseprite;*.ase\0All files\0*.*\0";
      case FileChoice::Video:
         return L"Videos (*.mp4, *.mov, *.m4v, *.avi, *.wmv, *.mkv, *.webm)\0*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv;*.webm\0All files\0*.*\0";
   }
   return L"All files\0*.*\0";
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
#else
bool hasNativeFileDialog()
{
   return false;
}

std::optional<std::filesystem::path> askForFileToOpen(FileChoice)
{
   return std::nullopt;
}
#endif
