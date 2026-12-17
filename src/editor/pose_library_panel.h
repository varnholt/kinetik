#pragma once

#include "editor/panel.h"

class Editor;

// Saved poses: store the current pose, key a stored one, or blend halfway towards it.
class PoseLibraryPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Left;
   }

   static constexpr const char* windowName = "Pose library";

   void draw(Editor& editor) override;

private:
   void drawSaveRow(Editor& editor);
   void drawPoses(Editor& editor);

   char _name[64] = "pose";
};
