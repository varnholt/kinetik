#include "editor/opengl.h"  // before GLFW, see there

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "editor/editor.h"
#include "editor/snapshot.h"
#include "editor/system_theme.h"
#include "editor/theme.h"
#include "editor/window_icon.h"
#include "io/utf8_path.h"

#ifdef __EMSCRIPTEN__
#include <GLFW/emscripten_glfw3.h>
#include <emscripten/emscripten.h>

#include "editor/browser_files.h"
#include "editor/browser_session.h"
#endif

namespace
{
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

#ifdef __EMSCRIPTEN__
   // The panel layout goes where the browser keeps it between visits (the settings and the
   // recent files are in the browser's local storage, see user_settings.cpp).
   static const std::string layoutFile = (browser_files::settingsFolder() / "imgui.ini").string();
   if (!snapshot.isActive())
   {
      io.IniFilename = layoutFile.c_str();
   }
   auto editorOwner = std::make_unique<Editor>(browser_files::settingsFolder());
#else
   auto editorOwner = std::make_unique<Editor>();
#endif
   Editor& editor = *editorOwner;
   editor.captureWindow = [window]
   {
      int width, height;
      glfwGetFramebufferSize(window, &width, &height);
      if (width <= 0 || height <= 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED))
      {
         return Image{};
      }
      GLint previous;
      glGetIntegerv(GL_READ_BUFFER, &previous);
      glReadBuffer(GL_FRONT);
      Image image = windowPixels(width, height);
      glReadBuffer(previous);
      for (Rgba& pixel : image.pixels)
      {
         pixel.a = 255;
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
#ifdef __EMSCRIPTEN__
   browser_session::addCommands(editor);
   browser_session::restore(editor);
#endif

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
         browser_session::update(frameLoop.editor);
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
