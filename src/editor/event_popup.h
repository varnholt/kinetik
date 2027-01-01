#pragma once

#include <string>

#include "core/slot_values.h"
#include "editor/panel.h"

class Editor;

// A small popup that adds or edits the event on a frame: a name (picked from the events the rig
// already has, or typed), and the optional values a game reads from it.
class EventPopup : public Panel
{
public:
   static constexpr const char* windowName = "event popup";

   const char* title() const override
   {
      return windowName;
   }

   // `event` -1 adds a new event on `frame`; otherwise edits that event's key there.
   void open(Editor& editor, int frame, int event);
   void draw(Editor& editor) override;

private:
   void drawNameChoices(Editor& editor);
   void drawSound(Editor& editor);
   void drawValues();
   void drawButtons(Editor& editor);
   void apply(Editor& editor);
   void applyChanges(Editor& editor);

   bool _openRequested = false;
   int _frame = 0;
   int _event = -1;
   std::string _name;
   EventValue _value;
   std::string _sound;       // the sound the event will play, empty for none
   std::string _soundError;  // why the last picked file cannot be used
};
