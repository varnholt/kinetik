#include "editor/main_menu.h"

#include <algorithm>

#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"

void MainMenu::addItem(const std::string& menu, std::string command)
{
   itemsOf(menu).push_back({std::move(command), {}});
}

void MainMenu::addSeparator(const std::string& menu)
{
   itemsOf(menu).push_back({});
}

void MainMenu::addCustomItem(const std::string& menu, std::function<void()> draw)
{
   itemsOf(menu).push_back({{}, std::move(draw)});
}

std::vector<MainMenu::Item>& MainMenu::itemsOf(const std::string& menu)
{
   auto it = std::ranges::find(_menus, menu, &Menu::name);
   if (it == _menus.end())
   {
      _menus.push_back({menu, {}});
      it = std::prev(_menus.end());
   }
   return it->items;
}

void MainMenu::draw(Editor& editor) const
{
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {theme::px(8), theme::px(6)});
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(10), theme::px(6)});
   const bool isOpen = ImGui::BeginMainMenuBar();
   ImGui::PopStyleVar(2);
   if (!isOpen)
   {
      return;
   }
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::px(8), theme::px(8)});
   for (const Menu& menu : _menus)
   {
      if (!ImGui::BeginMenu(menu.name.c_str()))
      {
         continue;
      }
      for (const Item& item : menu.items)
      {
         drawItem(editor, item);
      }
      ImGui::EndMenu();
   }
   ImGui::PopStyleVar();
   ImGui::EndMainMenuBar();
}

void MainMenu::drawItem(Editor& editor, const Item& item) const
{
   if (item.drawCustom)
   {
      item.drawCustom();
   }
   else if (item.command.empty())
   {
      ImGui::Separator();
   }
   else
   {
      drawCommandMenuItem(editor, item.command);
   }
}

void drawCommandMenuItem(Editor& editor, const std::string& command)
{
   const Command* c = editor.findCommand(command);
   if ((c != nullptr) && ImGui::MenuItem(c->name.c_str(), c->shortcutLabel.c_str(), false, c->isEnabled()))
   {
      c->run();
   }
}
