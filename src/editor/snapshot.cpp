#include "editor/snapshot.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include <imgui.h>

#include "core/parallel.h"
#include "editor/editor.h"
#include "editor/guides.h"
#include "editor/opengl.h"
#include "editor/preview_panel.h"
#include "io/utf8_path.h"

namespace
{
constexpr int initialWidth = 1600;  // the editor's first window size
constexpr int initialHeight = 960;
constexpr int snapshotFrames = 45;
constexpr int firstInputFrame = 10;
constexpr int framesAfterInput = 40;

// Tracks for the mix preview from "<a>><b>;<c>": tracks split by ';', animations played one after
// another split by '>'. Unknown names are skipped.
std::vector<MixTrack> parsePreviewTracks(const std::vector<Animation>& animations, const std::string& text)
{
   std::vector<MixTrack> tracks;
   std::istringstream trackStream(text);
   std::string trackText;
   while (std::getline(trackStream, trackText, ';'))
   {
      MixTrack track;
      std::istringstream stepStream(trackText);
      std::string name;
      while (std::getline(stepStream, name, '>'))
      {
         const auto it = std::ranges::find(animations, name, &Animation::name);
         if (it != animations.end())
         {
            track.steps.push_back({static_cast<int>(it - animations.begin())});
         }
      }
      tracks.push_back(track);
   }
   return tracks;
}

// Parts from ';'-separated paths, around the middle of the sprite cell.
void addSnapshotParts(Editor& editor, const std::string& value)
{
   std::vector<std::filesystem::path> files;
   std::istringstream paths(value);
   for (std::string path; std::getline(paths, path, ';');)
   {
      files.push_back(utf8Path(path.c_str()));
   }
   editor.addParts(files, editor.stageMiddle());
}

void applyStep(Editor& editor, const std::string& name, const std::string& value)
{
   if (name == "newcharacter")
   {
      editor.newCharacter();
      return;
   }
   if (name == "autorig")
   {
      editor.openAutoRig(utf8Path(value.c_str()));
      return;
   }
   if (name == "example")
   {
      const auto& examples = editor.examples();
      if (const auto it = std::ranges::find(examples, value, &Example::name); it != examples.end())
      {
         editor.openExample(*it);
      }
      return;
   }
   if (name == "guides")
   {
      editor.openGuides();
      return;
   }
   if (name == "guide")
   {
      if (const guides::Guide* guide = guides::find(value))
      {
         editor.startGuide(*guide);
      }
      return;
   }
   if (!editor.hasProject())
   {
      return;
   }
   if (name == "animation")
   {
      const auto& animations = editor.project().spine.animations;
      for (size_t i = 0; i < animations.size(); ++i)
      {
         if (animations[i].name == value)
         {
            editor.selectAnimation(static_cast<int>(i));
         }
      }
   }
   else if (name == "frame")
   {
      editor.setFrame(std::atoi(value.c_str()));
   }
   else if (name == "bone")
   {
      const auto& bones = editor.rig().bones;
      for (size_t i = 0; i < bones.size(); ++i)
      {
         if (bones[i].name == value)
         {
            editor.selectBone(static_cast<int>(i));
         }
      }
   }
   else if (name == "reference")
   {
      editor.project().settings.reference.animation = value;
   }
   else if (name == "palette")
   {
      editor.openCommandPalette(value);
   }
   else if (name == "export")
   {
      editor.openExportDialog();
   }
   else if (name == "newcycle")
   {
      editor.openNewCyclePopup();
   }
   else if (name == "motion")
   {
      editor.openMotionFromVideo(utf8Path(value.c_str()));
   }
   else if (name == "copyfrom")
   {
      editor.openCopyAnimations(utf8Path(value.c_str()));
   }
   else if (name == "graph")
   {
      editor.toggleGraph();
   }
   else if (name == "command")
   {
      editor.runCommand(value);
   }
   else if (name == "rig")
   {
      editor.toggleRigMode();
   }
   else if (name == "parts")
   {
      addSnapshotParts(editor, value);
   }
   else if (name == "part")
   {
      editor.selectPart(editor.rig().findSlot(value));
   }
   else if (name == "bonetool")
   {
      editor.rigTool = RigTool::Bones;
   }
   else if (name == "pathtool")
   {
      editor.rigTool = RigTool::Path;
   }
   else if (name == "meshtool")
   {
      editor.rigTool = RigTool::MeshPoints;
   }
   else if (name == "weighttool")
   {
      editor.rigTool = RigTool::Weights;
   }
   else if (name == "save")
   {
      editor.saveProject();
   }
   else if (name == "saveas")
   {
      editor.saveCharacterAs(utf8Path(value.c_str()));
   }
   else if (name == "skin")
   {
      editor.showSkin(editor.rig().findSkin(value).value_or(defaultSkin));
   }
   else if (name == "preview")
   {
      const size_t at = value.find('@');
      const double seconds = (at == std::string::npos) ? 0.0 : std::atof(value.c_str() + at + 1);
      editor.previewPanel().show(editor, parsePreviewTracks(editor.project().spine.animations, value.substr(0, at)), seconds);
   }
}
}  // namespace

Snapshot::Snapshot()
    : _path(std::getenv("KINETIK_SNAPSHOT")),
      _width(initialWidth),
      _height(initialHeight),
      _framesFolder(std::getenv("KINETIK_SNAPSHOT_FRAMES"))
{
   if (const char* size = std::getenv("KINETIK_SNAPSHOT_SIZE"))
   {
      std::sscanf(size, "%dx%d", &_width, &_height);
   }
   if (const char* steps = std::getenv("KINETIK_SNAPSHOT_STATE"))
   {
      _state = steps;
   }
}

bool Snapshot::isActive() const
{
   return _path != nullptr;
}

bool Snapshot::isRecording() const
{
   return _framesFolder != nullptr;
}

int Snapshot::width() const
{
   return _width;
}

int Snapshot::height() const
{
   return _height;
}

void Snapshot::applyState(Editor& editor)
{
   std::stringstream steps(_state);
   for (std::string step; std::getline(steps, step, ',');)
   {
      const size_t equals = step.find('=');
      const std::string name = step.substr(0, equals);
      const std::string value = (equals == std::string::npos) ? std::string() : step.substr(equals + 1);
      if (name == "wait")
      {
         _waitFrames = std::atoi(value.c_str());
         continue;
      }
      if ((name == "hover") || (name == "click") || (name == "rclick") || (name == "press") || (name == "release"))
      {
         MouseStep mouse;
         std::sscanf(value.c_str(), "%f:%f", &mouse.x, &mouse.y);
         mouse.button = (name == "rclick") ? ImGuiMouseButton_Right : ((name == "hover") ? -1 : ImGuiMouseButton_Left);
         mouse.isPressing = name != "release";
         mouse.isReleasing = name != "press";
         _mouse.add(mouse);
         continue;
      }
      if ((name == "save") || (name == "saveas"))
      {
         _finalSteps.emplace_back(name, value);  // after the mouse work
         continue;
      }
      applyStep(editor, name, value);
   }
}

void Snapshot::applyFinalSteps(Editor& editor)
{
   for (const auto& [name, value] : _finalSteps)
   {
      applyStep(editor, name, value);
   }
}

int Snapshot::frameCount() const
{
   return _waitFrames + std::max(snapshotFrames, firstInputFrame + _mouse.frameCount() + framesAfterInput);
}

void Snapshot::feedInput(int frame) const
{
   ImGuiIO& io = ImGui::GetIO();
   const int offset = frame - firstInputFrame - _waitFrames;
   if ((offset < 0) || _mouse.isEmpty())
   {
      // Keeps the real cursor, wherever it is on the desktop, from hovering anything.
      io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
      return;
   }
   const MouseFrame mouse = _mouse.frame(offset);
   io.AddMousePosEvent(mouse.x, mouse.y);
   if (mouse.pressedButton >= 0)
   {
      io.AddMouseButtonEvent(mouse.pressedButton, true);
   }
   if (mouse.releasedButton >= 0)
   {
      io.AddMouseButtonEvent(mouse.releasedButton, false);
   }
}

void Snapshot::save(int framebufferWidth, int framebufferHeight) const
{
   savePng(windowPixels(framebufferWidth, framebufferHeight), utf8Path(_path));
}

void Snapshot::recordFrame(int framebufferWidth, int framebufferHeight)
{
   _recordedFrames.push_back(windowPixels(framebufferWidth, framebufferHeight));
}

void Snapshot::saveRecordedFrames() const
{
   const std::filesystem::path folder = utf8Path(_framesFolder);
   runInParallel(
      static_cast<int>(_recordedFrames.size()),
      [&](int index)
      {
         char name[32];
         std::snprintf(name, sizeof(name), "frame_%04d.png", index);
         savePng(_recordedFrames[index], folder / name);
      }
   );
}

Image windowPixels(int framebufferWidth, int framebufferHeight)
{
   Image bottomUp(framebufferWidth, framebufferHeight);
   glReadPixels(0, 0, framebufferWidth, framebufferHeight, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.pixels.data());
   Image topDown(framebufferWidth, framebufferHeight);
   const size_t rowPixels = static_cast<size_t>(framebufferWidth);
   for (int row = 0; row < framebufferHeight; ++row)
   {
      std::copy_n(bottomUp.pixels.data() + (framebufferHeight - 1 - row) * rowPixels, rowPixels, topDown.pixels.data() + row * rowPixels);
   }
   return topDown;
}
