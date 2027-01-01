#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "core/image.h"
#include "core/rig_building.h"
#include "core/smooth_frames.h"
#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/importers.h"
#include "editor/rig_panel.h"
#include "editor/theme.h"
#include "editor/viewport_panel.h"
#include "editor/widgets.h"
#include "io/layered_file.h"
#include "io/spine_skeleton_file.h"
#include "io/utf8_path.h"

namespace
{
constexpr double partSpacing = 24.0;  // art pixels between parts added together
constexpr const char* newCharacterName = "character";
constexpr const char* skeletonExtension = ".json";
constexpr const char* projectExtension = ".kinetik.json";
constexpr float pathFieldWidth = 420.0f;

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
         paths.push_back(utf8Path(text.substr(start, end - start)));
      }
      start = end + 1;
   }
   return paths;
}

}  // namespace

void Editor::toggleRigMode()
{
   if (!hasProject())
   {
      return;
   }
   if (_isRigMode)
   {
      _isRigMode = false;
      if (_doesCellFollowRig)
      {
         fitCellToNewCharacter();
      }
      const int count = static_cast<int>(_project->spine.animations.size());
      selectAnimation(((_animationBeforeRig >= 0) && (_animationBeforeRig < count)) ? _animationBeforeRig : -1);
      showStatus("Rig mode off: pose and animate your character");
      return;
   }
   _animationBeforeRig = _animationIndex;
   const CellLayout& cell = _project->settings.pixel.cell;
   _doesCellFollowRig = (cell == CellLayout{}) || (cell == cellAroundSetupPose(*_project));
   selectAnimation(-1);
   _isRigMode = true;
   _isPlaying = false;
   bringToFront(RigPanel::windowName);
   showStatus("Rig mode: drop images in, drag a part's dot to place its joint, drop a loose part onto the part it hangs from");
}

// Outside Rig mode the stage shows only what lies in the sprite cell. Once there are animations,
// sprite sheets may depend on the cell's size, so it stays.
void Editor::fitCellToNewCharacter()
{
   if (!_project->spine.animations.empty())
   {
      return;
   }
   const CellLayout fitted = cellAroundSetupPose(*_project);
   if (fitted != _project->settings.pixel.cell)
   {
      editSettings("fit sprite cell", [&] { _project->settings.pixel.cell = fitted; });
   }
}

void Editor::selectPart(int slot)
{
   _selectedPart = slot;
   _selectedBone = (slot >= 0) ? rig().slots[slot].bone : -1;
   meshSettings.brushBone = -1;  // the weight brush starts on the new part's own bone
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
      Image image;
   };
   // Layered drawings bring their layers in place, as File > Import layers does.
   const std::vector<std::filesystem::path> layered = filesOfKinds(files, layeredFileKinds());
   for (const std::filesystem::path& file : layered)
   {
      importLayeredFile(file);
   }
   std::vector<Added> added;
   for (const std::filesystem::path& file : filesOfKinds(files, partImageKinds()))
   {
      if (auto image = loadPng(file))
      {
         const std::u8string stem = file.stem().u8string();
         added.push_back({std::string(stem.begin(), stem.end()), std::move(*image)});
      }
   }
   if (added.empty())
   {
      if (layered.empty())
      {
         showError(
            "No PNG image could be read there. Photoshop and Aseprite files come in with File > Import layers from Photoshop or Aseprite"
         );
      }
      return;
   }
   if (!hasProject())
   {
      newCharacter();  // images dropped on the start screen begin a character
      centre = stageMiddle();
   }
   if (!_isRigMode)
   {
      toggleRigMode();
   }
   // Several images are laid out in a grid around the drop point, so none hides another.
   const int columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(added.size()))));
   const int rows = static_cast<int>((added.size() + columns - 1) / columns);
   double cellWidth = 0;
   double cellHeight = 0;
   for (const Added& part : added)
   {
      cellWidth = std::max(cellWidth, part.image.width + partSpacing);
      cellHeight = std::max(cellHeight, part.image.height + partSpacing);
   }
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
            const int width = added[i].image.width;
            const int height = added[i].image.height;
            const std::string name = _project->addImage(added[i].name, std::move(added[i].image));
            last = addPart(*_project, name, width, height, position);
         }
         _project->loadPalette();  // the pixel preview needs the new colours
      }
   );
   selectPart(last);
   _viewportPanel->requestFit();  // the new parts are often laid out past the stage's edges
   showStatus(
      "Added " + std::to_string(added.size()) + ((added.size() == 1) ? " part" : " parts") +
      ". Drag the dot to the joint, then drop the part onto the one it hangs from."
   );
}

void Editor::chooseImagesToAdd()
{
   if (!hasNativeFileDialog())
   {
      _rigPathRequest = RigPathRequest::AddImages;
      return;
   }
   askForFilesToOpen(
      FileChoice::PartImages, [this](const std::vector<std::filesystem::path>& files) { addParts(files, _viewportPanel->partDropPoint()); }
   );
}

Vec2 Editor::stageMiddle()
{
   return {0, static_cast<double>(cell().height) * _project->settings.pixel.scale / 2};
}

void Editor::newCharacter()
{
   const std::filesystem::path untitled = std::filesystem::current_path() / (std::string(newCharacterName) + projectExtension);
   setProject(Project::create(untitled, std::string(newCharacterName) + skeletonExtension));
   _isUntitled = true;
   toggleRigMode();
   showStatus("New character: drop your part images onto the stage, or click Add images as parts");
}

void Editor::chooseCharacterLocation()
{
   if (!hasNativeFileDialog())
   {
      _rigPathRequest = RigPathRequest::SaveCharacter;
      return;
   }
   if (_openExample)
   {
      if (const auto folder = askForFileToSave(FileChoice::CopyFolder, std::filesystem::path(_openExample->name).wstring()))
      {
         saveExampleCopy(*folder);
      }
      return;
   }
   const std::filesystem::path suggested =
      _isUntitled ? std::filesystem::path(std::string(newCharacterName) + skeletonExtension) : _project->skeletonFile().filename();
   if (const auto file = askForFileToSave(FileChoice::Skeleton, suggested.wstring()))
   {
      saveCharacterAs(*file);
   }
}

void Editor::saveCharacterAs(const std::filesystem::path& skeleton)
{
   if (_openExample)
   {
      saveExampleCopy(skeleton);
      return;
   }
   std::filesystem::path file = skeleton;
   if (std::filesystem::is_directory(file))
   {
      file /= std::string(newCharacterName) + skeletonExtension;
   }
   // A .skel name saves Spine's binary format; any other name gets the JSON extension.
   if ((file.extension() != skeletonExtension) && !isSpineBinaryFile(file))
   {
      file += skeletonExtension;
   }
   const std::filesystem::path projectFile = file.parent_path() / (file.stem().string() + projectExtension);
   _project->moveTo(projectFile, file.filename().string());
   // Undo must not take back what the move changed: the paths are relative to the new place now.
   _history.changeEverySnapshot(
      [this](DocumentSnapshot& step)
      {
         step.layerSource.file = _project->settings.layerSource.file;
         step.settings.pixel.palette = _project->settings.pixel.palette;
         step.settings.exports.sheetName = _project->settings.exports.sheetName;
      }
   );
   _isUntitled = false;
   saveProject();
   rememberRecentFile(_project->projectFile().string());
}

const char* Editor::saveTitle() const
{
   if (_openExample)
   {
      return "Save a copy of the example";
   }
   return _isUntitled ? "Save the new character" : "Save as";
}

void Editor::drawRigPathPopup()
{
   if (_rigPathRequest == RigPathRequest::None)
   {
      return;
   }
   const bool isAddingSequence = _rigPathRequest == RigPathRequest::AddSequence;
   const bool isAddingImages = isAddingSequence || (_rigPathRequest == RigPathRequest::AddImages);
   const char* title = isAddingSequence ? "Add a picture sequence" : (isAddingImages ? "Add images as parts" : saveTitle());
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
      isAddingImages ? "PNG files or folders, separated by ;"
                     : (_openExample ? "a new folder for your copy of the example" : "folder or .json file to save the character as"),
      _rigPath,
      sizeof(_rigPath)
   );
   if (ImGui::Button("Cancel"))
   {
      _rigPathRequest = RigPathRequest::None;
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ui::primaryButton(isAddingImages ? "Add" : "Save"))
   {
      _rigPathRequest = RigPathRequest::None;
      ImGui::CloseCurrentPopup();
      const std::vector<std::filesystem::path> paths = splitPaths(_rigPath);
      if (paths.empty())
      {
         ImGui::EndPopup();
         return;
      }
      if (isAddingSequence)
      {
         addSequencePart(paths, _viewportPanel->partDropPoint());
      }
      else if (isAddingImages)
      {
         addParts(paths, _viewportPanel->partDropPoint());
      }
      else
      {
         saveCharacterAs(paths.front());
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
   const std::string name = rig().bones[bone].name;  // a copy: marking adds bones, which moves the list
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

   addCommand("Rig mode: build the character from images", "R", ImGuiKey_R, [this] { toggleRigMode(); }, hasProjectCheck);
   addCommand(
      "New character", "Ctrl+N", ImGuiMod_Ctrl | ImGuiKey_N, [this] { closeProjectThen([this] { newCharacter(); }); }, [] { return true; }
   );
   addCommand("Add images as parts...", "", 0, [this] { chooseImagesToAdd(); }, hasProjectCheck);
   addCommand("Add a picture sequence...", "", 0, [this] { chooseSequenceImages(); }, hasProjectCheck);
   addCommand(
      "Arrange tool (move parts, their joints and bones)",
      "V",
      ImGuiKey_V,
      [this] { rigTool = RigTool::Arrange; },
      inRigMode,
      CommandContext::RigMode
   );
   addCommand("Bone tool (draw bones)", "N", ImGuiKey_N, [this] { rigTool = RigTool::Bones; }, inRigMode, CommandContext::RigMode);
   addCommand(
      "Path tool (draw paths for tails and ropes)",
      "Shift+P",
      ImGuiMod_Shift | ImGuiKey_P,
      [this] { rigTool = RigTool::Path; },
      inRigMode,
      CommandContext::RigMode
   );
   addCommand(
      "Delete the selected part or bone", "Delete", ImGuiKey_Delete, [this] { deleteSelectedRigItem(); }, canDelete, CommandContext::RigMode
   );
   addCommand(
      "Rename the selected part or bone", "F2", ImGuiKey_F2, [this] { _rigPanel->startRename(); }, hasBone, CommandContext::RigMode
   );
   addCommand(
      "Hand or foot: set up IK for the selected part",
      "H",
      ImGuiKey_H,
      [this] { toggleSelectedLimbEnd(); },
      hasBone,
      CommandContext::RigMode
   );
   addCommand(
      "Bring the selected part forward", "Page Up", ImGuiKey_PageUp, [moveInOrder] { moveInOrder(1); }, hasPart, CommandContext::RigMode
   );
   addCommand(
      "Send the selected part backward",
      "Page Down",
      ImGuiKey_PageDown,
      [moveInOrder] { moveInOrder(-1); },
      hasPart,
      CommandContext::RigMode
   );
}
