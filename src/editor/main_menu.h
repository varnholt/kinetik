#pragma once

#include <functional>
#include <string>
#include <vector>

class Editor;

// The menu bar: menus of commands, drawn with their shortcuts and greyed out while a command is
// disabled. Menus appear in the order they are first named; extensions add their commands with
// addItem.
class MainMenu
{
public:
   void addItem(const std::string& menu, std::string command);
   void addSeparator(const std::string& menu);
   // An item drawn by its own function, for entries that are not one command (a submenu, a toggle).
   void addCustomItem(const std::string& menu, std::function<void()> draw);

   void draw(Editor& editor) const;

private:
   struct Item
   {
      std::string command;
      std::function<void()> drawCustom;  // with no command and no function: a separator
   };

   struct Menu
   {
      std::string name;
      std::vector<Item> items;
   };

   std::vector<Item>& itemsOf(const std::string& menu);
   void drawItem(Editor& editor, const Item& item) const;

   std::vector<Menu> _menus;
};

// Draws a menu item for a command: its name and shortcut, greyed out while it is disabled.
void drawCommandMenuItem(Editor& editor, const std::string& command);
