#pragma once

class Editor;

// Where a panel sits in the default layout.
enum class DockPlace
{
   Floating,    // dialogs and popups: not docked
   Left,        // animations, poses, skins, rig
   Centre,      // the stage
   Right,       // the pixel and mix previews
   RightLower,  // properties
   Bottom       // timeline and graph
};

// A panel or dialog of the editor. The editor draws every added one each frame, in the order they
// were added, and docks the panels into their place when it builds the default layout. Add new
// ones with Editor::addPanel.
class Panel
{
public:
   virtual ~Panel() = default;

   // The window title; it also names the window in the saved layout, so keep it stable.
   virtual const char* title() const = 0;

   virtual DockPlace dockPlace() const
   {
      return DockPlace::Floating;
   }

   // Drawn only while a project is open.
   virtual bool needsProject() const
   {
      return true;
   }

   virtual void draw(Editor& editor) = 0;
};
