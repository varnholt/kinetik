#pragma once

#include <string>

class Editor;

// Ctrl+K: every command with its shortcut, filtered as you type.
class CommandPalette
{
public:
   void open(const std::string& query = {});

   bool isOpen() const
   {
      return _isOpen;
   }

   void draw(Editor& editor);

private:
   bool _openRequested = false;
   bool _isOpen = false;
   char _query[128] = {};
   int _selected = 0;
};
