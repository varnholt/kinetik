#include "editor/history.h"

#include <algorithm>

void History::push(DocumentSnapshot before)
{
   _undo.push_back(std::move(before));
   if (_undo.size() > maxSteps)
   {
      _undo.erase(_undo.begin());
   }
   _redo.clear();
}

std::optional<DocumentSnapshot> History::undo(DocumentSnapshot current)
{
   if (_undo.empty())
   {
      return std::nullopt;
   }
   DocumentSnapshot previous = std::move(_undo.back());
   _undo.pop_back();
   current.label = previous.label;
   _redo.push_back(std::move(current));
   return previous;
}

std::optional<DocumentSnapshot> History::redo(DocumentSnapshot current)
{
   if (_redo.empty())
   {
      return std::nullopt;
   }
   DocumentSnapshot next = std::move(_redo.back());
   _redo.pop_back();
   current.label = next.label;
   _undo.push_back(std::move(current));
   return next;
}

void History::clear()
{
   _undo.clear();
   _redo.clear();
}

void History::changeEverySnapshot(const std::function<void(DocumentSnapshot&)>& change)
{
   std::ranges::for_each(_undo, change);
   std::ranges::for_each(_redo, change);
}

const std::string& History::nextUndoLabel() const
{
   static const std::string none;
   return _undo.empty() ? none : _undo.back().label;
}
