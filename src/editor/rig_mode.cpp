#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
// windows.h must come first: the other Windows headers rely on its definitions
#include <windows.h>

#include <commdlg.h>
#endif

#include <IconsFontAwesome6.h>

#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/rig_panel.h"
#include "editor/theme.h"
#include "editor/viewport_panel.h"
#include "editor/widgets.h"
#include "io/spine_rig_writer.h"

namespace
{
constexpr double partSpacing = 24.0;  // art pixels between parts added together
constexpr const char* newCharacterFileName = "character.json";
constexpr const char* skeletonExtension = ".json";
constexpr float pathFieldWidth = 420.0f;
#ifdef _WIN32
constexpr DWORD multiSelectBufferLength = 64 * 1024;  // wide characters: room for many file names
#endif

bool isPng(const std::filesystem::path& file)
{
   std::string extension = file.extension().string();
   std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return extension == ".png";
}

// The PNGs among `files`; a folder stands for the PNGs in it, in name order.
std::vector<std::filesystem::path> pngFiles(const std::vector<std::filesystem::path>& files)
{
   std::vector<std::filesystem::path> result;
   for (const std::filesystem::path& file : files)
   {
      std::error_code error;
      if (std::filesystem::is_directory(file, error))
      {
         std::vector<std::filesystem::path> inFolder;
         for (const auto& entry : std::filesystem::directory_iterator(file, error))
         {
            if (entry.is_regular_file() && isPng(entry.path()))
            {
               inFolder.push_back(entry.path());
            }
         }
         std::ranges::sort(inFolder);
         result.insert(result.end(), inFolder.begin(), inFolder.end());
      }
      else if (isPng(file))
      {
         result.push_back(file);
      }
   }
   return result;
}

// Paths typed into one field, separated by ';'.
std::vector<std::filesystem::path> splitPaths(const std::string& text)
{
   std::vector<std::filesystem::path> paths;
   size_t start = 0;
   while (start <= text.size())
   {
      const size_t end = std::min(text.find(';', start), text.size());
      if (end > start)
      {
         paths.emplace_back(reinterpret_cast<const char8_t*>(text.substr(start, end - start).c_str()));
      }
      start = end + 1;
   }
   return paths;
}

#ifdef _WIN32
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
#endif
}  // namespace

void Editor::openDroppedFiles(const std::vector<std::filesystem::path>& files)
{
   const std::vector<std::filesystem::path> images = pngFiles(files);
   if (images.empty())
   {
      if (!files.empty())
      {
         openProject(files.front());
      }
      return;
   }
   if (!hasProject())
   {
      showStatus("Start with File > New character, then drop your part images in");
      return;
   }
   addParts(images, _viewportPanel->partDropPoint());
}

void Editor::toggleRigMode()
{
   if (!hasProject())
   {
      return;
   }
   if (_isRigMode)
   {
      _isRigMode = false;
      const int count = static_cast<int>(_project->spine.animations.size());
      selectAnimation(((_animationBeforeRig >= 0) && (_animationBeforeRig < count)) ? _animationBeforeRig : -1);
      showStatus("Rig mode off: pose and animate your character");
      return;
   }
   _animationBeforeRig = _animationIndex;
   selectAnimation(-1);
   _isRigMode = true;
   _isPlaying = false;
   _rigPanel->requestFocus();
   showStatus("Rig mode: drop images in, drag a part's dot to place its joint, drop a loose part onto the part it hangs from");
}

void Editor::selectPart(int slot)
{
   _selectedPart = slot;
   _selectedBone = (slot >= 0) ? rig().slots[slot].bone : -1;
}

void Editor::editRig(const std::string& label, const std::function<void()>& change)
{
   if (!hasProject())
   {
      return;
   }
   beginEdit(label);
   changeRig(change);
}

void Editor::changeRig(const std::function<void()>& change)
{
   change();
   // Copies and selections of keys and poses point at bones by number, which may have changed.
   clipboardPose.reset();
   clipboardKeys.reset();
   selectedKeys.clear();
   _pendingPose.reset();
   if (_selectedBone >= static_cast<int>(rig().bones.size()))
   {
      _selectedBone = -1;
   }
   if (_selectedPart >= static_cast<int>(rig().slots.size()))
   {
      _selectedPart = -1;
   }
   documentChanged();
}

void Editor::addParts(const std::vector<std::filesystem::path>& files, Vec2 centre)
{
   struct Added
   {
      std::string name;
      int width;
      int height;
   };
   std::vector<Added> added;
   for (const std::filesystem::path& file : pngFiles(files))
   {
      if (const auto name = _project->addImage(file))
      {
         const Image* image = _project->image(*name);
         added.push_back({*name, image->width, image->height});
      }
   }
   if (added.empty())
   {
      showStatus("No PNG image could be read there");
      return;
   }
   if (!_isRigMode)
   {
      toggleRigMode();
   }
   // Several images are laid out in a grid around the drop point, so none hides another.
   const int columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(added.size()))));
   const int rows = static_cast<int>((added.size() + columns - 1) / columns);
   const double cellWidth = std::ranges::max(added, {}, &Added::width).width + partSpacing;
   const double cellHeight = std::ranges::max(added, {}, &Added::height).height + partSpacing;
   int last = -1;
   editRig(
      (added.size() == 1) ? "add part" : "add parts",
      [&]
      {
         for (size_t i = 0; i < added.size(); ++i)
         {
            const double column = static_cast<double>(i % columns) - (columns - 1) / 2.0;
            const double row = static_cast<double>(i / columns) - (rows - 1) / 2.0;
            const Vec2 position = centre + Vec2{column * cellWidth, -row * cellHeight};
            last = addPart(*_project, added[i].name, added[i].width, added[i].height, position);
         }
      }
   );
   selectPart(last);
   showStatus(
      "Added " + std::to_string(added.size()) + ((added.size() == 1) ? " part" : " parts") +
      ". Drag the dot to the joint, then drop the part onto the one it hangs from."
   );
}

void Editor::chooseImagesToAdd()
{
#ifdef _WIN32
   std::vector<wchar_t> buffer(multiSelectBufferLength, 0);
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = L"PNG images (*.png)\0*.png\0";
   ofn.lpstrFile = buffer.data();
   ofn.nMaxFile = multiSelectBufferLength;
   ofn.lpstrTitle = L"Add images as parts";
   ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
   if (GetOpenFileNameW(&ofn))
   {
      addParts(pickedFiles(buffer.data()), _viewportPanel->partDropPoint());
   }
#else
   _rigPathRequest = RigPathRequest::AddImages;
#endif
}

void Editor::chooseNewCharacterPath()
{
#ifdef _WIN32
   wchar_t file[MAX_PATH] = L"character.json";
   OPENFILENAMEW ofn{};
   ofn.lStructSize = sizeof(ofn);
   ofn.lpstrFilter = L"Spine skeleton (*.json)\0*.json\0";
   ofn.lpstrFile = file;
   ofn.nMaxFile = MAX_PATH;
   ofn.lpstrDefExt = L"json";
   ofn.lpstrTitle = L"New character: where to keep it (its images go into a folder next to it)";
   ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
   if (GetSaveFileNameW(&ofn))
   {
      createCharacter(std::filesystem::path(file));
   }
#else
   _rigPathRequest = RigPathRequest::NewCharacter;
#endif
}

void Editor::createCharacter(const std::filesystem::path& skeleton)
{
   std::filesystem::path file = skeleton;
   if (std::filesystem::is_directory(file))
   {
      file /= newCharacterFileName;
   }
   if (file.extension() != skeletonExtension)
   {
      file += skeletonExtension;
   }
   if (!saveEmptySkeleton(file))
   {
      showStatus("Could not create " + file.string() + ": check that the folder is writable");
      return;
   }
   openProject(file);
   if (hasProject())
   {
      toggleRigMode();
      showStatus("New character: drop your part images onto the stage, or click Add images");
   }
}

void Editor::drawRigPathPopup()
{
   if (_rigPathRequest == RigPathRequest::None)
   {
      return;
   }
   const bool isAddingImages = _rigPathRequest == RigPathRequest::AddImages;
   const char* title = isAddingImages ? "Add images" : "New character";
   if (!ImGui::IsPopupOpen(title))
   {
      ImGui::OpenPopup(title);
   }
   if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      _rigPathRequest = RigPathRequest::None;
      return;
   }
   ImGui::SetNextItemWidth(theme::px(pathFieldWidth));
   ImGui::InputTextWithHint(
      "##path",
      isAddingImages ? "PNG files or folders, separated by ;" : "folder or .json file for the new character",
      _rigPath,
      sizeof(_rigPath)
   );
   if (ImGui::Button("Cancel"))
   {
      _rigPathRequest = RigPathRequest::None;
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ui::primaryButton(isAddingImages ? "Add" : "Create"))
   {
      _rigPathRequest = RigPathRequest::None;
      ImGui::CloseCurrentPopup();
      const std::vector<std::filesystem::path> paths = splitPaths(_rigPath);
      if (paths.empty())
      {
         ImGui::EndPopup();
         return;
      }
      if (isAddingImages)
      {
         addParts(paths, _viewportPanel->partDropPoint());
      }
      else
      {
         createCharacter(paths.front());
      }
   }
   ImGui::EndPopup();
}

void Editor::deleteSelectedRigItem()
{
   const int part = _selectedPart;
   const int bone = _selectedBone;
   const std::string name = (part >= 0) ? rig().slots[part].name : rig().bones[bone].name;
   editRig(
      (part >= 0) ? "delete part" : "delete bone",
      [&]
      {
         if (part >= 0)
         {
            deletePart(*_project, part);
         }
         else
         {
            deleteBone(*_project, bone);
         }
      }
   );
   selectBone(-1);
   showStatus("Deleted " + name + " (Ctrl+Z brings it back)");
}

void Editor::toggleSelectedLimbEnd()
{
   const int bone = _selectedBone;
   const std::string& name = rig().bones[bone].name;
   if (limbEndConstraint(rig(), bone) >= 0)
   {
      editRig("unmark hand or foot", [&] { unmarkLimbEnd(*_project, bone); });
      showStatus(name + " is no longer a hand or foot");
      return;
   }
   if (!canBeLimbEnd(rig(), bone))
   {
      showStatus("A hand or foot hangs below two parts (hand, forearm, upper arm): attach those first");
      return;
   }
   editRig("mark hand or foot", [&] { markLimbEnd(*_project, bone); });
   showStatus(name + " is a hand or foot now: in posing, drag its orange ring and the limb follows");
}

void Editor::registerRigCommands()
{
   auto add = [this](std::string name, std::string label, ImGuiKeyChord chord, std::function<void()> run, std::function<bool()> enabled)
   { addCommand(std::move(name), std::move(label), chord, std::move(run), std::move(enabled)); };
   auto hasProjectCheck = [this] { return hasProject(); };
   auto inRigMode = [this] { return _isRigMode; };
   // The root holds everything and stays.
   auto canDelete = [this]
   { return _isRigMode && ((_selectedPart >= 0) || ((_selectedBone >= 0) && (rig().bones[_selectedBone].parent >= 0))); };
   auto hasPart = [this] { return _isRigMode && (_selectedPart >= 0); };
   auto hasBone = [this] { return _isRigMode && (_selectedBone >= 0); };
   auto moveInOrder = [this](int step)
   {
      const int part = _selectedPart;
      editRig("change draw order", [&] { moveInDrawOrder(*_project, part, part + step); });
      selectPart(std::clamp(part + step, 0, static_cast<int>(rig().slots.size()) - 1));
   };

   add("Rig mode: build the character from images", "R", ImGuiKey_R, [this] { toggleRigMode(); }, hasProjectCheck);
   add("New character...", "", 0, [this] { chooseNewCharacterPath(); }, [] { return true; });
   add("Add images as parts...", "", 0, [this] { chooseImagesToAdd(); }, hasProjectCheck);
   add("Arrange tool (move parts, their joints and bones)", "V", ImGuiKey_V, [this] { rigTool = RigTool::Arrange; }, inRigMode);
   add("Bone tool (draw bones)", "N", ImGuiKey_N, [this] { rigTool = RigTool::Bones; }, inRigMode);
   add("Delete the selected part or bone", "Delete", ImGuiKey_Delete, [this] { deleteSelectedRigItem(); }, canDelete);
   add("Rename the selected part or bone", "F2", ImGuiKey_F2, [this] { _rigPanel->startRename(); }, hasBone);
   add("Hand or foot: set up IK for the selected part", "H", ImGuiKey_H, [this] { toggleSelectedLimbEnd(); }, hasBone);
   add("Bring the selected part forward", "Page Up", ImGuiKey_PageUp, [moveInOrder] { moveInOrder(1); }, hasPart);
   add("Send the selected part backward", "Page Down", ImGuiKey_PageDown, [moveInOrder] { moveInOrder(-1); }, hasPart);
}
