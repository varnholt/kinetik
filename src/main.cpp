#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <filesystem>
#include <string>

#include "editor/editor.h"

namespace
{
constexpr int initialWidth = 1600;
constexpr int initialHeight = 960;
Editor* droppedFilesTarget = nullptr;

void onDrop(GLFWwindow*, int count, const char** paths)
{
   if ((droppedFilesTarget != nullptr) && (count > 0))
   {
      droppedFilesTarget->openProject(std::filesystem::u8path(paths[0]));
   }
}

void applyStyle()
{
   ImGui::StyleColorsDark();
   ImGuiStyle& style = ImGui::GetStyle();
   style.WindowRounding = 4;
   style.FrameRounding = 3;
   style.GrabRounding = 3;
   style.TabRounding = 3;
   style.Colors[ImGuiCol_WindowBg] = {0.11f, 0.11f, 0.14f, 1.0f};
}
}  // namespace

int main(int argc, char** argv)
{
   if (!glfwInit())
   {
      return 1;
   }
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
   GLFWwindow* window = glfwCreateWindow(initialWidth, initialHeight, "Pixel Puppet", nullptr, nullptr);
   if (window == nullptr)
   {
      glfwTerminate();
      return 1;
   }
   glfwMakeContextCurrent(window);
   glfwSwapInterval(1);

   IMGUI_CHECKVERSION();
   ImGui::CreateContext();
   ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
   applyStyle();
   ImGui_ImplGlfw_InitForOpenGL(window, true);
   ImGui_ImplOpenGL3_Init("#version 130");

   Editor editor;
   droppedFilesTarget = &editor;
   glfwSetDropCallback(window, onDrop);
   if (argc > 1)
   {
      editor.openProject(std::filesystem::u8path(argv[1]));
   }

   std::string title;
   while (!glfwWindowShouldClose(window))
   {
      glfwPollEvents();
      ImGui_ImplOpenGL3_NewFrame();
      ImGui_ImplGlfw_NewFrame();
      ImGui::NewFrame();
      editor.drawFrame();
      ImGui::Render();

      int width = 0;
      int height = 0;
      glfwGetFramebufferSize(window, &width, &height);
      glViewport(0, 0, width, height);
      glClearColor(0.08f, 0.08f, 0.1f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      glfwSwapBuffers(window);

      if (const std::string t = editor.windowTitle(); t != title)
      {
         title = t;
         glfwSetWindowTitle(window, title.c_str());
      }
   }

   droppedFilesTarget = nullptr;
   ImGui_ImplOpenGL3_Shutdown();
   ImGui_ImplGlfw_Shutdown();
   ImGui::DestroyContext();
   glfwDestroyWindow(window);
   glfwTerminate();
   return 0;
}
