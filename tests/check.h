#pragma once

#include <functional>
#include <string>

// Records one test result: whether it held, and what was checked.
using Check = std::function<void(bool condition, const std::string& what)>;

// Slot colours, draw order, events and hitboxes (test_slot_keys.cpp).
void testSlotKeys(const Check& check);

// Meshes, weights and deform keys (test_meshes.cpp).
void testMeshes(const Check& check);

// Paths and path constraints (test_paths.cpp).
void testPaths(const Check& check);

// Follow-through: physics constraints, their simulation, baking and Spine files (test_physics.cpp).
void testPhysics(const Check& check);

// Motion paths: arcs of bone tips and editing by moving their points (test_motion_path.cpp).
void testMotionPath(const Check& check);

// Texture atlases, smooth frames, PNG sequences and videos (test_smooth_output.cpp).
void testSmoothOutput(const Check& check);

// Script and compiled plugins: loading, exporting, editing, panels and errors (test_plugins.cpp).
void testPlugins(const Check& check);

// The editor's shortcuts and importers (test_editor.cpp), when the editor is built.
void testEditor(const Check& check);

// Copying animations to another character (test_retarget.cpp).
void testRetarget(const Check& check);
// Auto-rig: bones and parts suggested for a drawing (test_auto_rig.cpp).
void testAutoRig(const Check& check);

// The live link protocol, its server and the C++ game client (test_live_link.cpp).
void testLiveLink(const Check& check);

// Acting out: recorded drags turned into keys (test_act_out.cpp).
void testActOut(const Check& check);
