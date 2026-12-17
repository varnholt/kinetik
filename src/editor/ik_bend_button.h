#pragma once

#include <imgui.h>

class Editor;

// The small "flip bend" button next to the selected arm's or leg's IK handle on the stage:
// one click turns an elbow or knee that bends the wrong way around. `handle` is the IK
// target's position on screen.
void drawIkBendButton(Editor& editor, ImVec2 handle);
