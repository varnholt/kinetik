#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <random>
#include <string>

// Records one test result: whether it held, and what was checked.
using Check = std::function<void(bool condition, const std::string& what)>;

// The folder this test run writes its files into: its own, so test runs at the same time (CI jobs,
// several worktrees) never write over each other's files. main removes it at the end.
inline const std::filesystem::path& testTempRoot()
{
   static const std::filesystem::path root = []
   {
      const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
      const std::string unique = std::to_string(std::random_device{}()) + "_" + std::to_string(stamp);
      auto folder = std::filesystem::temp_directory_path() / ("kinetik_tests_" + unique);
      std::filesystem::create_directories(folder);
      return folder;
   }();
   return root;
}

// An empty folder for one test's files, e.g. the settings of an editor, so tests never write into
// the working folder.
inline std::filesystem::path emptyTestFolder(const std::string& name)
{
   const auto folder = testTempRoot() / name;
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   return folder;
}

// Slot colours, draw order, events and hitboxes (test_slot_keys.cpp).
void testSlotKeys(const Check& check);

// What bones inherit from their parents: Spine's transform modes (test_bone_transforms.cpp).
void testBoneTransforms(const Check& check);

// Bones copying other bones: Spine's transform constraints (test_transform_constraints.cpp).
void testTransformConstraints(const Check& check);

// Animations played by a dial: Spine 4.3's sliders (test_sliders.cpp).
void testSliders(const Check& check);

// Meshes, weights and deform keys (test_meshes.cpp).
void testMeshes(const Check& check);

// Paths and path constraints (test_paths.cpp).
void testPaths(const Check& check);

// Pictures playing a list of images: Spine's sequence attachments (test_sequences.cpp).
void testSequences(const Check& check);
// The sounds of events: files, mixing, saving, the editor and videos (test_sounds.cpp).
void testSounds(const Check& check);
// Masks: Spine's clipping attachments (test_clipping.cpp).
void testClipping(const Check& check);

// Follow-through: physics constraints, their simulation, baking and Spine files (test_physics.cpp).
void testPhysics(const Check& check);

// Finger tracking: hand crops, finger bones and how they follow a track (test_fingers.cpp).
void testFingerTracking(const Check& check);

// Motion paths: arcs of bone tips and editing by moving their points (test_motion_path.cpp).
void testMotionPath(const Check& check);

// Texture atlases, smooth frames, PNG sequences and videos (test_smooth_output.cpp).
void testSmoothOutput(const Check& check);
void testWebPage(const Check& check);

// Work spread over helper threads that are kept between calls (test_parallel.cpp).
void testParallel(const Check& check);

// Script and compiled plugins: loading, exporting, editing, panels and errors (test_plugins.cpp).
void testPlugins(const Check& check);

// The editor's shortcuts and importers (test_editor.cpp), when the editor is built.
void testEditor(const Check& check);

// The guides that show people how to do things, step by step (test_guides.cpp).
void testGuides(const Check& check);

// AI agents: kinetik_mcp over standard input and output, and tool calls reaching an open editor
// (test_agents.cpp), when the editor is built.
void testAgents(const Check& check);

// Spine binary skeletons (.skel): reading, writing and round trips (test_spine_binary.cpp).
void testSpineBinary(const Check& check);

// Copying animations to another character (test_retarget.cpp).
void testRetarget(const Check& check);
// Auto-rig: bones and parts suggested for a drawing (test_auto_rig.cpp).
void testAutoRig(const Check& check);

// The live link protocol, its server and the C++ game client (test_live_link.cpp).
void testLiveLink(const Check& check);

// Acting out: recorded drags turned into keys (test_act_out.cpp).
void testActOut(const Check& check);
