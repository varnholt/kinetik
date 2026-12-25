#include "editor/plugins_panel.h"

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/editor_plugins.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
// The newest messages of a plugin worth showing; the rest are older news.
constexpr size_t shownMessages = 5;

void drawPlugin(EditorPlugins& plugins, Plugin& plugin)
{
   ImGui::PushID(plugin.file().string().c_str());
   bool isEnabled = plugin.isLoaded();
   if (ImGui::Checkbox("##enabled", &isEnabled))
   {
      plugins.setEnabled(plugin, isEnabled);
   }
   ui::tooltip(isEnabled ? "On: click to turn it off" : "Off: click to load it");
   ImGui::SameLine();
   ImGui::TextUnformatted(plugin.name().c_str());
   ImGui::SameLine();
   ImGui::TextDisabled("%s", plugin.isScript() ? "script" : "add-on");
   ui::tooltip(plugin.file().string().c_str());
   if (!plugin.error().empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().danger);
      ImGui::TextWrapped("%s", plugin.error().c_str());
      ImGui::PopStyleColor();
   }
   const auto& messages = plugin.messages();
   for (size_t i = (messages.size() > shownMessages) ? (messages.size() - shownMessages) : 0; i < messages.size(); ++i)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
      ImGui::TextWrapped("%s", messages[i].c_str());
      ImGui::PopStyleColor();
   }
   ImGui::PopID();
}
}  // namespace

void PluginsPanel::draw(Editor& editor)
{
   EditorPlugins& plugins = editor.plugins();
   if (!ImGui::Begin(windowName))
   {
      ImGui::End();
      return;
   }
   if (ImGui::Button(ICON_FA_ROTATE "  Reload"))
   {
      plugins.reload();
      editor.showStatus("Plugins loaded again");
   }
   ui::tooltip("Loads every plugin again, e.g. after changing a script");
   ImGui::Spacing();
   drawPluginList(editor);
   ImGui::End();
}

void PluginsPanel::drawPluginList(Editor& editor)
{
   EditorPlugins& plugins = editor.plugins();
   if (plugins.manager().plugins().empty())
   {
      ui::emptyState(
         ICON_FA_PUZZLE_PIECE, "No plugins", "Put .lua scripts into a plugins folder: your own one, or one next to the project."
      );
   }
   for (const auto& plugin : plugins.manager().plugins())
   {
      drawPlugin(plugins, *plugin);
      ImGui::Separator();
   }
   for (const auto& folder : plugins.defaultFolders())
   {
      ui::hint(("Folder: " + folder.string()).c_str());
   }
}
