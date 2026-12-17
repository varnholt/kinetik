#pragma once

#include <vector>

#include "core/animation_mixer.h"
#include "editor/texture.h"

class Editor;

// Plays animations together as a game would: one after another with a crossfade, and on
// several tracks at once. Read-only: it never changes the animations, so it needs no undo.
class PreviewPanel
{
public:
   static constexpr const char* windowName = "Mix preview";

   void draw(Editor& editor);

   // Shows `tracks` paused at `seconds` and brings the panel to the front.
   void show(const std::vector<MixTrack>& tracks, double seconds);

private:
   void drawTransport(Editor& editor);
   void drawStage(Editor& editor, float height);
   void drawTracks(Editor& editor);
   void drawTrack(Editor& editor, size_t index);
   void addTrack(Editor& editor);
   void advance(Editor& editor);

   std::vector<MixTrack> _tracks;
   double _seconds = 0;
   bool _isPlaying = false;
   bool _isFocusRequested = false;
   Texture _sprite{Texture::Filter::Pixelated};
};
