#pragma once

class Editor;

// Playback controls, a filmstrip of sprite frames, and the key rows (dopesheet).
class TimelinePanel
{
public:
   void draw(Editor& editor);

private:
   void drawTransport(Editor& editor);
   void drawFilmstrip(Editor& editor);
   void drawKeyRows(Editor& editor);

   int _dragFromFrame = -1;
   float _cellWidth = 44.0f;
};
