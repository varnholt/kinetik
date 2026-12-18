#pragma once

#include <string>
#include <vector>

#include "editor/panel.h"

class Editor;
struct Command;

// Ctrl+K: every command with its shortcut, filtered as you type.
class CommandPalette : public Panel
{
public:
   static constexpr const char* windowName = "Commands";

   const char* title() const override
   {
      return windowName;
   }

   bool needsProject() const override
   {
      return false;
   }

   void open(const std::string& query = {});

   bool isOpen() const
   {
      return _isOpen;
   }

   void draw(Editor& editor) override;

private:
   struct Match
   {
      const Command* command;
      std::vector<size_t> positions;  // of the matched characters in the command's name
   };

   void drawSearchField();
   std::vector<Match> findMatches(Editor& editor) const;
   void moveSelection(int matchCount);
   const Command* drawMatchList(const std::vector<Match>& matches);

   bool _openRequested = false;
   bool _isOpen = false;
   char _query[128] = {};
   int _selected = 0;
};
