#pragma once

#include <string>

#include "core/slot_values.h"

class Editor;

// A small popup that adds or edits the event on a frame: a name (picked from the events the rig
// already has, or typed), and the optional values a game reads from it.
class EventPopup
{
public:
   // `event` -1 adds a new event on `frame`; otherwise edits that event's key there.
   void open(Editor& editor, int frame, int event);
   void draw(Editor& editor);

private:
   void drawNameChoices(Editor& editor);
   void drawValues();
   void drawButtons(Editor& editor);
   void apply(Editor& editor);

   bool _openRequested = false;
   int _frame = 0;
   int _event = -1;
   std::string _name;
   EventValue _value;
};
