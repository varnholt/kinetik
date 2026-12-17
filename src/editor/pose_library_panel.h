#pragma once

class Editor;

// Saved poses: store the current pose, key a stored one, or blend halfway towards it.
class PoseLibraryPanel
{
public:
   static constexpr const char* windowName = "Pose library";

   void draw(Editor& editor);

private:
   void drawSaveRow(Editor& editor);
   void drawPoses(Editor& editor);

   char _name[64] = "pose";
};
