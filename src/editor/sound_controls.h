#pragma once

class Editor;

// The mute button and the volume of the editor's sounds, for the timeline and the preferences.
namespace sound_controls
{
void draw(Editor& editor);

// How wide they are on screen.
float width();

// Whether the open character has a sound to hear, and the editor can play it.
bool isNeeded(Editor& editor);
}  // namespace sound_controls
