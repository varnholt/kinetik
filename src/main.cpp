#include "editor/opengl.h"  // before GLFW, see there

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <stb_image_write.h>

#include "editor/editor.h"
#include "editor/preview_panel.h"
#include "editor/scripted_mouse.h"
#include "editor/system_theme.h"
#include "editor/theme.h"
#include "editor/window_icon.h"

#ifdef __EMSCRIPTEN__
#include <GLFW/emscripten_glfw3.h>
#include <emscripten/emscripten.h>

#include "editor/browser_files.h"
#endif

namespace
{
// GLFW and the command line hand over paths as UTF-8.
std::filesystem::path utf8Path(const char* text)
{
   return std::filesystem::path(reinterpret_cast<const char8_t*>(text));
}

constexpr int initialWidth = 1600;
constexpr int initialHeight = 960;
constexpr int snapshotFrames = 45;
constexpr int firstInputFrame = 10;
constexpr int framesAfterInput = 40;
// A recording runs on this clock however long the editor takes to draw a frame, so it plays at the
// editor's real speed even where a big character draws slower than the screen.
constexpr float recordedFramesPerSecond = 60.0f;
Editor* windowEditor = nullptr;  // gets the window's dropped files and close requests

void onDrop(GLFWwindow*, int count, const char** paths)
{
   if (windowEditor == nullptr)
   {
      return;
   }
   std::vector<std::filesystem::path> files;
   for (int i = 0; i < count; ++i)
   {
      files.push_back(utf8Path(paths[i]));
   }
   windowEditor->openDroppedFiles(files);
}

// Closing the window with unsaved changes asks first; the window closes once they are saved or let go.
void onCloseRequest(GLFWwindow* window)
{
   if ((windowEditor == nullptr) || !windowEditor->hasUnsavedChanges())
   {
      return;
   }
   glfwSetWindowShouldClose(window, GLFW_FALSE);
   windowEditor->closeProjectThen([window] { glfwSetWindowShouldClose(window, GLFW_TRUE); });
}

float displayScale(GLFWwindow* window)
{
   if (const char* forced = std::getenv("KINETIK_UI_SCALE"))
   {
      return static_cast<float>(std::atof(forced));
   }
   float x = 1.0f;
   float y = 1.0f;
   glfwGetWindowContentScale(window, &x, &y);
   return std::max(1.0f, x);
}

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

// Developer aid, so the look of every screen can be checked without a person at the screen:
//   KINETIK_SNAPSHOT=<file.png>      saves the window after a few frames and quits
//   KINETIK_SNAPSHOT_SIZE=<w>x<h>    window size in pixels
//   KINETIK_SNAPSHOT_STATE=<steps>   comma-separated: animation=<name>, frame=<n>, bone=<name>,
//                                        reference=<name>, palette=<query>, export, newcycle, graph, skin=<name>,
//                                        motion=<video> (motion from video), copyfrom=<project> (copy animations),
//                                        autorig=<picture> (Auto-rig; empty: the parts), command=<name> (runs it),
//                                        wait=<frames> (before the mouse steps),
//                                        preview=<a>><b>;<c>@<seconds> (mix preview tracks),
//                                        newcharacter, example=<name> (opens an example), saveas=<file.json>,
//                                        rig (Rig mode), parts=<png or folder>;<...> (added mid-stage),
//                                        part=<name>, bonetool, pathtool, meshtool, weighttool, save (at the end),
//                                        and mouse input fed to the editor, one step after the
//                                        other: hover=<x>:<y>, click=<x>:<y>, rclick=<x>:<y>, and
//                                        press=<x>:<y> ... release=<x>:<y> for a left-button drag;
//                                        a hover glides there, so drags look continuous
//   KINETIK_SNAPSHOT_FRAMES=<folder> also saves every frame there (frame_0000.png, ...), with the
//                                        mouse cursor drawn: a recording of the run at 60 frames a
//                                        second of editor time
//   KINETIK_UI_SCALE=<factor>        display scale instead of the monitor's
// The layout is never saved in snapshot runs.
class Snapshot
{
public:
   Snapshot()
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

   bool isActive() const
   {
      return _path != nullptr;
   }

   int width() const
   {
      return _width;
   }

   int height() const
   {
      return _height;
   }

   void applyState(Editor& editor)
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

   // Saving, once the mouse steps are done.
   void applyFinalSteps(Editor& editor)
   {
      for (const auto& [name, value] : _finalSteps)
      {
         applyStep(editor, name, value);
      }
   }

   // Frames to draw before the window is saved.
   int frameCount() const
   {
      return _waitFrames + std::max(snapshotFrames, firstInputFrame + _mouse.frameCount() + framesAfterInput);
   }

   // Feeds the mouse steps to ImGui. The position is sent on every frame, after the backend's,
   // which reports the real cursor.
   void feedInput(int frame) const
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

   bool isRecording() const
   {
      return _framesFolder != nullptr;
   }

   void save(int framebufferWidth, int framebufferHeight) const
   {
      std::vector<unsigned char> pixels = readWindow(framebufferWidth, framebufferHeight);
      stbi_write_png(_path, framebufferWidth, framebufferHeight, 4, pixels.data(), framebufferWidth * 4);
   }

   // Kept in memory and written at the end, side by side: writing a picture takes longer than
   // drawing a frame.
   void recordFrame(int framebufferWidth, int framebufferHeight)
   {
      _recordedFrames.push_back(readWindow(framebufferWidth, framebufferHeight));
      _recordedWidth = framebufferWidth;
      _recordedHeight = framebufferHeight;
   }

   void saveRecordedFrames() const
   {
      const std::filesystem::path folder = utf8Path(_framesFolder);
      std::filesystem::create_directories(folder);
      std::atomic<size_t> next{0};
      const auto writeFrames = [&]
      {
         for (size_t index = next++; index < _recordedFrames.size(); index = next++)
         {
            char name[32];
            std::snprintf(name, sizeof(name), "frame_%04zu.png", index);
            const std::string path = (folder / name).string();
            stbi_write_png(path.c_str(), _recordedWidth, _recordedHeight, 4, _recordedFrames[index].data(), _recordedWidth * 4);
         }
      };
      std::vector<std::thread> writers;
      for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
      {
         writers.emplace_back(writeFrames);
      }
      for (std::thread& writer : writers)
      {
         writer.join();
      }
   }

   // The window's pixels, top row first.
   static std::vector<unsigned char> readWindow(int framebufferWidth, int framebufferHeight)
   {
      const size_t rowBytes = static_cast<size_t>(framebufferWidth) * 4;
      std::vector<unsigned char> bottomUp(rowBytes * framebufferHeight);
      glReadPixels(0, 0, framebufferWidth, framebufferHeight, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
      std::vector<unsigned char> topDown(bottomUp.size());
      for (int row = 0; row < framebufferHeight; ++row)
      {
         std::copy_n(bottomUp.data() + (framebufferHeight - 1 - row) * rowBytes, rowBytes, topDown.data() + row * rowBytes);
      }
      return topDown;
   }

private:
   static void applyStep(Editor& editor, const std::string& name, const std::string& value)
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

   // Parts from ';'-separated paths, around the middle of the sprite cell.
   static void addSnapshotParts(Editor& editor, const std::string& value)
   {
      std::vector<std::filesystem::path> files;
      std::istringstream paths(value);
      for (std::string path; std::getline(paths, path, ';');)
      {
         files.push_back(utf8Path(path.c_str()));
      }
      editor.addParts(files, editor.stageMiddle());
   }

   const char* _path = std::getenv("KINETIK_SNAPSHOT");
   int _width = initialWidth;
   int _height = initialHeight;
   std::string _state;
   const char* _framesFolder = std::getenv("KINETIK_SNAPSHOT_FRAMES");
   ScriptedMouse _mouse;
   std::vector<std::vector<unsigned char>> _recordedFrames;
   int _recordedWidth = 0;
   int _recordedHeight = 0;
   int _waitFrames = 0;
   std::vector<std::pair<std::string, std::string>> _finalSteps;
};

// What the editor's frames share from one to the next.
struct FrameLoop
{
   Editor& editor;
   Snapshot snapshot;
   GLFWwindow* window;
   int snapshotFrame = 0;
   int frame = 0;
   std::string title;
   float displayScale = 1.0f;
   bool isSystemDark = true;
   bool wasFocused = false;
   bool wasFollowingSystem = false;
};

// Applies the look the artist chose, between frames. The system's dark or light setting is read
// when "follow system" is picked and whenever the window comes back to the front, which is where
// someone who just changed it returns.
void followAppearance(FrameLoop& loop)
{
   const Appearance& appearance = loop.editor.appearance();
   const bool isFocused = glfwGetWindowAttrib(loop.window, GLFW_FOCUSED) != 0;
   const bool isFollowingSystem = appearance.theme == ThemeChoice::FollowSystem;
   if (isFollowingSystem && (!loop.wasFollowingSystem || (isFocused && !loop.wasFocused)))
   {
      loop.isSystemDark = isSystemThemeDark();
   }
   loop.wasFocused = isFocused;
   loop.wasFollowingSystem = isFollowingSystem;
   if (theme::use(appearance, loop.displayScale, loop.isSystemDark))
   {
      // made again from the new fonts by the next frame
      ImGui_ImplOpenGL3_DestroyFontsTexture();
   }
}

// One frame of the editor: input, panels, drawing. False once a snapshot run is done.
bool runFrame(FrameLoop& loop)
{
   Editor& editor = loop.editor;
   Snapshot& snapshot = loop.snapshot;
   GLFWwindow* window = loop.window;
   bool isRunning = true;
   glfwPollEvents();
   followAppearance(loop);
   ImGui_ImplOpenGL3_NewFrame();
   ImGui_ImplGlfw_NewFrame();
   if (snapshot.isActive())
   {
      snapshot.feedInput(loop.frame);
   }
   if (snapshot.isRecording())
   {
      ImGui::GetIO().DeltaTime = 1.0f / recordedFramesPerSecond;
   }
   ImGui::NewFrame();
   editor.drawFrame();
   ImGui::Render();

   int width = 0;
   int height = 0;
   glfwGetFramebufferSize(window, &width, &height);
   glViewport(0, 0, width, height);
   const ImVec4 clear = theme::colors().appBackground;
   glClearColor(clear.x, clear.y, clear.z, 1.0f);
   glClear(GL_COLOR_BUFFER_BIT);
   ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
   if (snapshot.isRecording())
   {
      snapshot.recordFrame(width, height);
   }
   if (snapshot.isActive() && (++loop.frame == loop.snapshotFrame))
   {
      snapshot.save(width, height);
      if (snapshot.isRecording())
      {
         snapshot.saveRecordedFrames();
      }
      snapshot.applyFinalSteps(editor);
      isRunning = false;
   }
   glfwSwapBuffers(window);

   if (const std::string title = editor.windowTitle(); title != loop.title)
   {
      loop.title = title;
      glfwSetWindowTitle(window, title.c_str());
   }
   return isRunning;
}
}  // namespace

int main(int argc, char** argv)
{
   if (!glfwInit())
   {
      return 1;
   }
   Snapshot snapshot;
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, opengl::contextMajorVersion);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, opengl::contextMinorVersion);
   if constexpr (opengl::isCoreProfile)
   {
      glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
      glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   }
   glfwWindowHint(GLFW_SCALE_TO_MONITOR, snapshot.isActive() ? GLFW_FALSE : GLFW_TRUE);
   GLFWwindow* window = glfwCreateWindow(snapshot.width(), snapshot.height(), "Kinetik", nullptr, nullptr);
   if (window == nullptr)
   {
      glfwTerminate();
      return 1;
   }
   setWindowIcon(window);
#ifdef __EMSCRIPTEN__
   // the canvas fills the browser window and follows its size
   emscripten_glfw_make_canvas_resizable(window, "window", nullptr);
#endif
   glfwMakeContextCurrent(window);
#ifndef __EMSCRIPTEN__
   // the browser paces the frames itself
   glfwSwapInterval(1);
#endif

   IMGUI_CHECKVERSION();
   ImGui::CreateContext();
   ImGuiIO& io = ImGui::GetIO();
   io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
   io.ConfigWindowsMoveFromTitleBarOnly = true;
   if (snapshot.isActive())
   {
      io.IniFilename = nullptr;
      // Drawn into the window, so the recording shows where the scripted mouse acts.
      io.MouseDrawCursor = snapshot.isRecording();
   }
   ImGui_ImplGlfw_InitForOpenGL(window, true);
   ImGui_ImplOpenGL3_Init(opengl::shaderVersion);

   auto editorOwner = std::make_unique<Editor>();
   Editor& editor = *editorOwner;
   editor.captureWindow = [window]
   {
      int width, height;
      glfwGetFramebufferSize(window, &width, &height);
      if (width <= 0 || height <= 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED))
      {
         return Image{};
      }
      Image image(width, height);
      GLint previous;
      glGetIntegerv(GL_READ_BUFFER, &previous);
      glReadBuffer(GL_FRONT);
      const auto pixels = Snapshot::readWindow(width, height);
      glReadBuffer(previous);
      for (size_t i = 0; i < image.pixels.size(); ++i)
      {
         image.pixels[i] = {pixels[i * 4], pixels[i * 4 + 1], pixels[i * 4 + 2], 255};
      }
      return image;
   };
   windowEditor = &editor;
   glfwSetDropCallback(window, onDrop);
   glfwSetWindowCloseCallback(window, onCloseRequest);
   if (argc > 1)
   {
      editor.openFile(utf8Path(argv[1]));
   }
   snapshot.applyState(editor);

   const int snapshotFrame = snapshot.frameCount();
#ifdef __EMSCRIPTEN__
   // The browser calls one frame at a time from its animation callback and keeps the page until it
   // is closed: the call below does not return, so the frames' state must outlive main.
   static FrameLoop loop{*editorOwner.release(), std::move(snapshot), window, snapshotFrame};
   loop.displayScale = displayScale(window);
   emscripten_set_main_loop_arg(
      [](void* state)
      {
         FrameLoop& frameLoop = *static_cast<FrameLoop*>(state);
         runFrame(frameLoop);
         browser_files::update(frameLoop.editor.isExporting());
      },
      &loop,
      0,
      true
   );
#else
   FrameLoop loop{editor, std::move(snapshot), window, snapshotFrame};
   loop.displayScale = displayScale(window);
   while (!glfwWindowShouldClose(window))
   {
      if (!runFrame(loop))
      {
         glfwSetWindowShouldClose(window, GLFW_TRUE);
      }
   }
#endif

   windowEditor = nullptr;
   ImGui_ImplOpenGL3_Shutdown();
   ImGui_ImplGlfw_Shutdown();
   ImGui::DestroyContext();
   glfwDestroyWindow(window);
   glfwTerminate();
   return 0;
}
