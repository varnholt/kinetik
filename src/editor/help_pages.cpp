#include "editor/help_pages.h"

#include <array>

#include <imgui.h>

std::span<const HelpPage> help_pages::tutorials()
{
   static constexpr std::array pages{firstAnimation, rigging, walking, swaying, exporting};
   return pages;
}

void help_pages::open(const HelpPage& page)
{
   const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
   if (platform.Platform_OpenInShellFn != nullptr)
   {
      platform.Platform_OpenInShellFn(ImGui::GetCurrentContext(), page.url);
   }
}
