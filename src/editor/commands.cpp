#include "editor/commands.h"

bool canOverlap(CommandContext a, CommandContext b)
{
   return (a == b) || (a == CommandContext::Everywhere) || (b == CommandContext::Everywhere);
}

namespace
{
// The earlier command goes before the later one on purpose; shortcuts run the first match.
bool isDeliberateOrder(const Command& earlier, const Command& later)
{
   return earlier.goesBefore == later.name;
}

bool sharesShortcut(const Command& a, const Command& b)
{
   return b.hasShortcut(a.chord) || b.hasShortcut(a.secondChord);
}
}  // namespace

std::vector<std::pair<const Command*, const Command*>> findShortcutClashes(const std::vector<Command>& commands)
{
   std::vector<std::pair<const Command*, const Command*>> clashes;
   for (size_t i = 0; i < commands.size(); ++i)
   {
      for (size_t j = i + 1; j < commands.size(); ++j)
      {
         const Command& earlier = commands[i];
         const Command& later = commands[j];
         if (sharesShortcut(earlier, later) && canOverlap(earlier.context, later.context) && !isDeliberateOrder(earlier, later))
         {
            clashes.emplace_back(&earlier, &later);
         }
      }
   }
   return clashes;
}
