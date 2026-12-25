#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/image.h"
#include "editor/scripted_mouse.h"

class Editor;

// Developer aid, so the look of every screen can be checked without a person at the screen:
//   KINETIK_SNAPSHOT=<file.png>      saves the window after a few frames and quits
//   KINETIK_SNAPSHOT_SIZE=<w>x<h>    window size in pixels
//   KINETIK_SNAPSHOT_STATE=<steps>   comma-separated: animation=<name>, frame=<n>, bone=<name>,
//                                        reference=<name>, palette=<query>, export, newcycle, graph, skin=<name>,
//                                        motion=<video> (motion from video), copyfrom=<project> (copy animations),
//                                        autorig=<picture> (Auto-rig; empty: the parts), command=<name> (runs it),
//                                        wait=<frames> (before the mouse steps),
//                                        preview=<a>><b>;<c>@<seconds> (mix preview tracks),
//                                        newcharacter, example=<name> (opens an example), saveas=<file.json>,
//                                        rig (Rig mode), parts=<png or folder>;<...> (added mid-stage),
//                                        part=<name>, bonetool, pathtool, meshtool, weighttool, save (at the end),
//                                        and mouse input fed to the editor, one step after the
//                                        other: hover=<x>:<y>, click=<x>:<y>, rclick=<x>:<y>, and
//                                        press=<x>:<y> ... release=<x>:<y> for a left-button drag;
//                                        a hover glides there, so drags look continuous
//   KINETIK_SNAPSHOT_FRAMES=<folder> also saves every frame there (frame_0000.png, ...), with the
//                                        mouse cursor drawn: a recording of the run at 60 frames a
//                                        second of editor time
//   KINETIK_UI_SCALE=<factor>        display scale instead of the monitor's (read where the window is made)
// The layout is never saved in snapshot runs.
class Snapshot
{
public:
   Snapshot();

   bool isActive() const;
   bool isRecording() const;

   // The window size the run asks for.
   int width() const;
   int height() const;

   // Applies the steps of KINETIK_SNAPSHOT_STATE; saving waits for applyFinalSteps.
   void applyState(Editor& editor);
   // Saving, once the mouse steps are done.
   void applyFinalSteps(Editor& editor);

   // Frames to draw before the window is saved.
   int frameCount() const;

   // Feeds the mouse steps to ImGui. The position is sent on every frame, after the backend's,
   // which reports the real cursor.
   void feedInput(int frame) const;

   // Saves the window's framebuffer as the snapshot picture.
   void save(int framebufferWidth, int framebufferHeight) const;

   // Kept in memory and written at the end, side by side: writing a picture takes longer than
   // drawing a frame.
   void recordFrame(int framebufferWidth, int framebufferHeight);
   void saveRecordedFrames() const;

private:
   const char* _path = nullptr;
   int _width = 0;
   int _height = 0;
   std::string _state;
   const char* _framesFolder = nullptr;
   ScriptedMouse _mouse;
   std::vector<Image> _recordedFrames;
   int _waitFrames = 0;
   std::vector<std::pair<std::string, std::string>> _finalSteps;
};

// The pixels of the window's current read buffer, top row first, as OpenGL holds them (alpha included).
Image windowPixels(int framebufferWidth, int framebufferHeight);
