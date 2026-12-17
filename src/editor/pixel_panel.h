#pragma once

#include <imgui.h>

class Editor;

// The sprite result: zoomed, at real size, and next to or over the game's own frame.
class PixelPanel
{
public:
   void draw(Editor& editor);

private:
   void drawReferencePicker(Editor& editor);

   int _zoom = 6;
   bool _overlay = false;
   ImVec4 _background{0.16f, 0.16f, 0.23f, 1.0f};
   char _filter[64] = {};
};
