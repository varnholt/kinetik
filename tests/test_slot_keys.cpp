// Tests for slot colours, blend modes, draw order, events and hitboxes: how they render, key, round-trip
// through Spine JSON and reach the sheet exports.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/animation_mixer.h"
#include "core/cycle_tools.h"
#include "core/frame_metadata.h"
#include "core/hitboxes.h"
#include "core/key_edits.h"
#include "core/physics.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "core/slot_edits.h"
#include "core/sway.h"
#include "exporters/aseprite_sheet.h"
#include "exporters/engine_spriteset.h"
#include "io/spine_json.h"

namespace
{
constexpr int canvasSize = 8;
const Rgba white{255, 255, 255, 255};
const Rgba blue{0, 0, 255, 255};

bool near(double a, double b, double tolerance = 1e-3)
{
   return std::abs(a - b) <= tolerance;
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = std::filesystem::temp_directory_path() / "kinetik_tests" / name;
   std::filesystem::create_directories(path.parent_path());
   std::ofstream(path) << text;
   return path;
}

Image solid(Rgba color)
{
   Image image(canvasSize, canvasSize);
   for (Rgba& p : image.pixels)
   {
      p = color;
   }
   return image;
}

// Two full-canvas squares on one bone: "back" (white) under "front" (blue).
Rig makeTwoSlotRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   for (const char* name : {"back", "front"})
   {
      SlotData slot;
      slot.name = name;
      slot.setupAttachment = name;
      RegionAttachment region;
      region.name = name;
      region.width = canvasSize;
      region.height = canvasSize;
      slot.attachments.push_back(region);
      rig.slots.push_back(slot);
   }
   return rig;
}

// The centre pixel of the two-slot rig drawn in `pose`.
Rgba centreOf(const Rig& rig, const Pose& pose)
{
   static const Image whiteImage = solid(white);
   static const Image blueImage = solid(blue);
   Image canvas(canvasSize, canvasSize);
   RenderOptions options;
   options.view.d = -1;
   options.view.tx = canvasSize / 2.0;
   options.view.ty = canvasSize / 2.0;
   renderPose(
      rig, pose, solveWorld(rig, pose), [](const std::string& name) { return (name == "back") ? &whiteImage : &blueImage; }, options, canvas
   );
   return canvas.at(canvasSize / 2, canvasSize / 2);
}

void testRenderingColorAndOrder(const Check& check)
{
   const Rig rig = makeTwoSlotRig();
   Animation a;
   a.frameCount = 10;
   check(centreOf(rig, samplePose(rig, a, 0)) == blue, "the front slot covers the back one");

   setKeyHoldingBefore(a.drawOrder, 4, DrawOrder{1, 0}, setupDrawOrder(2));
   check(centreOf(rig, samplePose(rig, a, 3)) == blue, "before a draw order key the setup order holds");
   check(centreOf(rig, samplePose(rig, a, 4)) == white, "a draw order key brings the back slot to the front");

   Animation tint;
   tint.frameCount = 10;
   setKeyHoldingBefore(tint.colors[1], 2, Color{1, 1, 1, 0}, Color{});
   check(centreOf(rig, samplePose(rig, tint, 1)) == blue, "before a colour key the setup colour holds");
   check(centreOf(rig, samplePose(rig, tint, 2)) == white, "an alpha of zero hides the slot");
   setKey(tint.colors[1], 6, Color{1, 1, 1, 1});
   const Rgba halfway = centreOf(rig, samplePose(rig, tint, 4));
   check((halfway.r > 100) && (halfway.r < 155) && (halfway.b == 255), "colour keys fade into each other");

   Rig tinted = makeTwoSlotRig();
   tinted.slots[1].dark = Color{1, 0, 0};
   check(centreOf(tinted, setupPose(tinted)) == (Rgba{255, 0, 255, 255}), "tint black adds red to blue and preserves its blue channel");
   tinted.slots[0].color = {1, 0, 0, 1};
   Pose hidden = setupPose(tinted);
   hidden.attachments[1].reset();
   check(centreOf(tinted, hidden) == (Rgba{255, 0, 0, 255}), "a slot colour tints the image");
}

// A grey part (front) over a red one (back), as each blend mode lays it on.
void testBlendModes(const Check& check)
{
   static const Image redImage = solid(Rgba{200, 0, 0, 255});
   static const Image greyImage = solid(Rgba{128, 128, 128, 255});
   auto centre = [](BlendMode blend, bool withBack)
   {
      Rig rig = makeTwoSlotRig();
      rig.slots[1].blend = blend;
      Pose pose = setupPose(rig);
      if (!withBack)
      {
         pose.attachments[0].reset();
      }
      Image canvas(canvasSize, canvasSize);
      RenderOptions options;
      options.view.d = -1;
      options.view.tx = canvasSize / 2.0;
      options.view.ty = canvasSize / 2.0;
      renderPose(
         rig,
         pose,
         solveWorld(rig, pose),
         [](const std::string& name) { return (name == "back") ? &redImage : &greyImage; },
         options,
         canvas
      );
      return canvas.at(canvasSize / 2, canvasSize / 2);
   };
   check(centre(BlendMode::Normal, true) == (Rgba{128, 128, 128, 255}), "a normal part covers what is behind it");
   check(centre(BlendMode::Additive, true) == (Rgba{255, 128, 128, 255}), "an additive part adds its light to what is behind it");
   check(centre(BlendMode::Multiply, true) == (Rgba{100, 0, 0, 255}), "a multiplied part darkens what is behind it");
   check(centre(BlendMode::Screen, true) == (Rgba{228, 128, 128, 255}), "a screened part brightens what is behind it");
   for (BlendMode blend : {BlendMode::Additive, BlendMode::Multiply, BlendMode::Screen})
   {
      check(centre(blend, false) == (Rgba{128, 128, 128, 255}), "on an empty canvas every blend mode shows the part as it is");
   }

   const std::string json = R"({
      "skeleton": {"spine": "4.1.00"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "fire", "bone": "root", "attachment": "fire", "blend": "additive"},
                {"name": "soot", "bone": "root", "attachment": "soot", "blend": "multiply"},
                {"name": "body", "bone": "root", "attachment": "body"}],
      "skins": [{"name": "default", "attachments": {
         "fire": {"fire": {"width": 4, "height": 4}}, "soot": {"soot": {"width": 4, "height": 4}}, "body": {"body": {"width": 4, "height": 4}}
      }}]
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("blend.json", json), {});
   check(loaded.ok && (loaded.document.rig.slots[0].blend == BlendMode::Additive), "a slot's blend mode loads");
   if (!loaded.ok)
   {
      return;
   }
   SpineDocument edited = loaded.document;
   edited.rig.slots[1].blend = BlendMode::Normal;
   edited.rig.slots[2].blend = BlendMode::Screen;
   const OrderedJson saved = toSpineJson(edited);
   check(saved["slots"][0]["blend"] == "additive", "a blend mode is saved");
   check(!saved["slots"][1].contains("blend"), "a slot set back to normal leaves the blend mode out");
   check(saved["slots"][2]["blend"] == "screen", "a newly chosen blend mode is saved");
}

// The mix preview plays colour and draw order keys as the animations do on their own.
void testMixPlaysColorAndOrder(const Check& check)
{
   const Rig rig = makeTwoSlotRig();
   std::vector<Animation> animations(2);
   for (Animation& animation : animations)
   {
      animation.frameCount = 10;
   }
   setKey(animations[0].colors[1], 0, Color{1, 1, 1, 0});
   setKey(animations[1].drawOrder, 0, DrawOrder{1, 0});
   const std::vector<MixTrack> fadeOnly{{{{0, 0.2}}, 1.0}};
   check(centreOf(rig, mixTracks(rig, animations, fadeOnly, 0.1)) == white, "a keyed colour plays in the mix preview");
   const std::vector<MixTrack> orderOnTop{{{{0, 0.2}}, 1.0}, {{{1, 0.2}}, 1.0}};
   const Pose layered = mixTracks(rig, animations, orderOnTop, 0.1);
   check(layered.drawOrder == (DrawOrder{1, 0}), "a keyed draw order on a higher track plays in the mix");
   check(layered.colors[1].a == 0, "the colour of the track below stays where the higher track keys none");
}

void testDrawOrderMoves(const Check& check)
{
   const DrawOrder order{0, 1, 2, 3};
   check(movedInDrawOrder(order, {1}, DrawStep::Forward) == (DrawOrder{0, 2, 1, 3}), "bring forward moves one place");
   check(movedInDrawOrder(order, {1}, DrawStep::Backward) == (DrawOrder{1, 0, 2, 3}), "send backward moves one place");
   check(movedInDrawOrder(order, {0, 1}, DrawStep::ToFront) == (DrawOrder{2, 3, 0, 1}), "bring to front keeps the moved slots in order");
   check(movedInDrawOrder(order, {3}, DrawStep::ToBack) == (DrawOrder{3, 0, 1, 2}), "send to back");
   check(movedInDrawOrder(order, {3}, DrawStep::Forward) == order, "the front slot cannot move further forward");
   check(movedToPosition(order, 0, 2) == (DrawOrder{1, 2, 0, 3}), "a dragged slot lands where it is dropped");
   check(completeDrawOrder({2, 7, 2}, 3) == (DrawOrder{2, 0, 1}), "a draw order is completed with the missing slots");
}

void testEventKeys(const Check& check)
{
   const Rig rig = makeTwoSlotRig();
   Animation walk;
   walk.frameCount = 8;
   setKey(walk.events[0], 1, EventValue{.intValue = 3});
   setKey(walk.bones[0].rotate, 0, 0.0);
   closeLoop(rig, walk);
   check(walk.events[0].size() == 1, "closing the loop does not fire an event twice");
   mirrorFirstHalf(rig, walk);
   check((walk.events[0].size() == 2) && (walk.events[0][1].frame == 5), "the mirrored second step fires the same event");

   const KeySelection moved = moveSelectedKeys(walk, {{Channel::Event, 0, 1}}, 1);
   check(moved.contains({Channel::Event, 0, 2}) && (walk.events[0][0].value.intValue == 3), "event keys move like other keys");
   insertFrames(walk, 0, 1);
   check(walk.events[0][0].frame == 3, "inserting a frame moves the events after it");
}

void testSpineSlotTimelines(const Check& check)
{
   const std::string json = R"({
      "skeleton": {"spine": "4.1.00"},
      "bones": [{"name": "root"}, {"name": "arm", "parent": "root", "length": 20}],
      "slots": [
         {"name": "body", "bone": "root", "attachment": "body", "color": "ff808080", "dark": "ff0000"},
         {"name": "arm", "bone": "arm", "attachment": "arm"},
         {"name": "hit", "bone": "arm", "attachment": "hit"}
      ],
      "skins": [{"name": "default", "attachments": {
         "body": {"body": {"width": 10, "height": 10}},
         "arm": {"arm": {"width": 4, "height": 20}},
         "hit": {"hit": {"type": "boundingbox", "vertexCount": 3, "vertices": [0, 0, 20, 0, 10, 5]},
                 "weighted": {"type": "boundingbox", "vertexCount": 1, "vertices": [1, 0, 1, 2, 1]}}
      }}],
      "events": {"footstep": {"int": 1, "string": "grass"}, "spawn": {}},
      "animations": {"swing": {
         "slots": {
            "body": {"alpha": [{"time": 0.1, "value": 0.5}]},
            "arm": {"rgba": [{"color": "ffffffff", "curve": [0.05, 1, 0.1, 1, 0.05, 1, 0.1, 1, 0.05, 1, 0.1, 1, 0.05, 1, 0.1, 1]},
                             {"time": 0.2, "color": "ff0000ff"}],
                    "rgba2": [{"light": "ffffffff", "dark": "000000"}]}
         },
         "drawOrder": [{"time": 0.1, "offsets": [{"slot": "arm", "offset": -1}]}, {"time": 0.3}],
         "events": [{"time": 0.1, "name": "footstep"}, {"time": 0.2, "name": "footstep", "int": 2}, {"time": 0.2, "name": "spawn"}]
      }}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("slot_keys.json", json), {});
   check(loaded.ok, "a skeleton with colour, draw order and event timelines loads");
   if (!loaded.ok)
   {
      return;
   }
   const Rig& rig = loaded.document.rig;
   check(near(rig.slots[0].color.g, 128.0 / 255.0) && near(rig.slots[0].color.a, 128.0 / 255.0), "the setup colour of a slot loads");
   check((rig.slots[2].boundingBoxes.size() == 1) && near(rig.slots[2].boundingBoxes[0].vertices[1].x, 20), "bounding boxes load");
   check((rig.events.size() == 2) && (rig.events[0].defaults.intValue == 1), "event definitions load");

   const Animation& swing = loaded.document.animations.at(0);
   const Pose before = samplePose(rig, swing, 2);
   check(near(before.colors[0].a, 128.0 / 255.0), "before an alpha key the setup alpha holds");
   check(near(samplePose(rig, swing, 3).colors[0].a, 0.5), "an alpha key keeps the setup colour's red, green and blue");
   check(swing.colors.at(1)[0].curve.type == CurveType::Bezier, "colour keys keep their curves");
   check(samplePose(rig, swing, 3).drawOrder == (DrawOrder{1, 0, 2}), "draw order offsets become an order");
   check(samplePose(rig, swing, 9).drawOrder == setupDrawOrder(3), "a draw order key without offsets is the setup order");
   check(
      (swing.events.at(0).size() == 2) && (swing.events.at(0)[0].value.stringValue == "grass") &&
         (swing.events.at(0)[1].value.intValue == 2),
      "event keys load with their definition's values"
   );

   SpineDocument edited = loaded.document;
   edited.rig.slots[2].boundingBoxes[0].vertices.push_back({0, 5});
   edited.rig.slots[0].color = {};
   check(edited.rig.slots[0].dark == Color{1, 0, 0}, "Spine tint black loads");
   edited.rig.slots[0].dark = Color{0, 1, 0};
   setKey(edited.animations[0].drawOrder, 6, DrawOrder{2, 1, 0});
   setKey(edited.animations[0].events[1], 6, EventValue{.stringValue = "bat"});
   const OrderedJson saved = toSpineJson(edited);
   check(saved["slots"][0]["dark"] == "00ff00", "Spine tint black saves as RGB");
   check(!saved["slots"][0].contains("color"), "a white setup colour is left out");
   check(saved["animations"]["swing"]["slots"]["arm"].contains("rgba2"), "two-colour tint keys survive a save");
   check(saved["skins"][0]["attachments"]["hit"].contains("weighted"), "weighted bounding boxes survive a save");
   const SpineLoadResult again = loadSpineJson(writeTemporary("slot_keys_saved.json", saved.dump()), {});
   check(again.ok, "the saved skeleton loads again");
   if (!again.ok)
   {
      return;
   }
   const Animation& swingAgain = again.document.animations.at(0);
   check(again.document.rig.slots[2].boundingBoxes[0].vertices.size() == 4, "an edited bounding box survives a save");
   check(swingAgain.colors.at(1)[0].curve == swing.colors.at(1)[0].curve, "colour curves survive a save");
   check(samplePose(again.document.rig, swingAgain, 6).drawOrder == (DrawOrder{2, 1, 0}), "draw order keys survive a save");
   check(swingAgain.events.at(1).back().value.stringValue == "bat", "events survive a save");
   check(!saved["animations"]["swing"]["events"][1].contains("string"), "an event key leaves out its definition's values");
}

// Tint black is keyed per slot and frame, with the light colour, as Spine's two-colour keys.
void testTintBlackKeys(const Check& check)
{
   Rig rig = makeTwoSlotRig();
   rig.slots[1].dark = Color{0, 0, 0, 1};
   Animation flash;
   flash.frameCount = 10;
   setKeyHoldingBefore(flash.darkColors[1], 4, Color{1, 0, 0, 1}, Color{0, 0, 0, 1});
   check(centreOf(rig, samplePose(rig, flash, 3)) == blue, "before a tint black key the setup tint black holds");
   check(centreOf(rig, samplePose(rig, flash, 4)) == (Rgba{255, 0, 255, 255}), "a tint black key turns the black of the part red");
   setKey(flash.darkColors[1], 8, Color{0, 0, 0, 1});
   check(near(samplePose(rig, flash, 6).darkColors[1]->r, 0.5), "tint black keys fade into each other");

   const KeySelection moved = moveSelectedKeys(flash, {{Channel::DarkColor, 1, 8}}, 1);
   check(moved == KeySelection{{Channel::DarkColor, 1, 9}}, "tint black keys move in the dopesheet like other keys");
   deleteKeys(flash, moved);
   check(flash.darkColors.at(1).back().frame == 4, "and are deleted like them");

   std::vector<Animation> animations{flash};
   const Pose mixed = mixTracks(rig, animations, {{{{0, 0.2}}, 1.0}}, 5 * flash.frameMilliseconds / millisecondsPerSecond);
   check(centreOf(rig, mixed) == (Rgba{255, 0, 255, 255}), "the mix preview plays tint black keys");

   const std::string json = R"({
      "skeleton": {"spine": "4.2.00"},
      "bones": [{"name": "root"}],
      "slots": [{"name": "body", "bone": "root", "attachment": "body", "dark": "000000"}],
      "skins": [{"name": "default", "attachments": {"body": {"body": {"width": 10, "height": 10}}}}],
      "animations": {"hit": {"slots": {"body": {"rgba2": [
         {"light": "ffffffff", "dark": "000000", "curve": "stepped"},
         {"time": 0.1, "light": "ff8080ff", "dark": "ff0000"},
         {"time": 0.2, "light": "ffffffff", "dark": "000000"}
      ]}}}}
   })";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("tint_black.json", json), {});
   check(loaded.ok, "a skeleton with two-colour keys loads");
   if (!loaded.ok)
   {
      return;
   }
   const Animation& hit = loaded.document.animations.at(0);
   const Pose flashed = samplePose(loaded.document.rig, hit, 3);
   check(
      (hit.darkColors.at(0).size() == 3) && near(flashed.darkColors[0]->r, 1) && near(flashed.colors[0].g, 128.0 / 255.0),
      "two-colour keys play their tint black and light colour"
   );
   check(hit.darkColors.at(0)[0].curve.type == CurveType::Stepped, "two-colour keys keep their easing");
   const OrderedJson saved = toSpineJson(loaded.document);
   const OrderedJson& keys = saved["animations"]["hit"]["slots"]["body"]["rgba2"];
   check(
      (keys.size() == 3) && (keys[1]["dark"] == "ff0000") && (keys[1]["light"] == "ff8080ff"), "tint black keys save as two-colour keys"
   );
   check(!saved["animations"]["hit"]["slots"]["body"].contains("rgba"), "the light colour is saved once, with the tint black");
   const SpineLoadResult again = loadSpineJson(writeTemporary("tint_black_saved.json", saved.dump()), {});
   const auto sameKeys = [](const Keys<Color>& x, const Keys<Color>& y) {
      return std::ranges::equal(
         x, y, [](const Key<Color>& k, const Key<Color>& l) { return (k.frame == l.frame) && (k.value == l.value); }
      );
   };
   check(
      again.ok && sameKeys(again.document.animations.at(0).darkColors.at(0), hit.darkColors.at(0)) &&
         sameKeys(again.document.animations.at(0).colors.at(0), hit.colors.at(0)),
      "tint black keys survive a save"
   );
}

// A project with one bone and its 40 x 20 image, at four art pixels per sprite pixel.
Project makeHitboxProject()
{
   Project project;
   project.settings.pixel.scale = 4;
   project.spine.rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   project.spine.rig.bones.push_back({"fist", 0, {0, 0}, 0, {1, 1}, 0, ""});
   SlotData slot;
   slot.name = "fist";
   slot.bone = 1;
   slot.setupAttachment = "fist";
   RegionAttachment region;
   region.name = "fist";
   region.width = 40;
   region.height = 20;
   slot.attachments.push_back(region);
   project.spine.rig.slots.push_back(slot);
   project.poses.push_back({"rest", setupPose(project.spine.rig)});
   return project;
}

// A hitbox on a swaying bone follows the sway in the exported frame data.
void testHitboxesFollowSway(const Check& check)
{
   Project project = makeHitboxProject();
   Rig& rig = project.spine.rig;
   rig.bones[1].length = 40;
   addHitbox(project, 1);
   makeSway(rig, 1, swayStyles().front());
   Animation dash;
   dash.frameCount = 12;
   dash.loopMode = LoopMode::Once;
   setKey(dash.bones[0].translate, 0, Vec2{0, 0});
   setKey(dash.bones[0].translate, 3, Vec2{0, 80});
   constexpr int frame = 4;
   const Pose keyed = samplePose(rig, dash, frame);
   const FrameMetadata swaying = frameMetadata(project, dash, frame);
   check(
      !swaying.hitboxes.empty() && (swaying.hitboxes != frameMetadata(project, dash, frame, keyed).hitboxes),
      "a hitbox on a swaying bone moves with the sway"
   );
}

void testHitboxes(const Check& check)
{
   Project project = makeHitboxProject();
   Animation punch;
   punch.frameCount = 4;
   setKey(punch.bones[1].translate, 2, Vec2{8, 0});
   setKey(punch.events[0], 2, EventValue{.intValue = 5});
   project.spine.rig.events.push_back({"hit", {}, {}});
   project.spine.animations.push_back(punch);

   const int slot = addHitbox(project, 1);
   const Rig& rig = project.spine.rig;
   check((rig.slots.size() == 2) && (rig.slots[slot].name == "fist_hitbox"), "a hitbox gets a slot of its own");
   check(project.poses[0].pose.attachments.size() == 2, "saved poses learn about the new slot");
   const Pose pose = setupPose(rig);
   const std::vector<PlacedHitbox> shown = visibleHitboxes(rig, pose, solveWorld(rig, pose));
   check((shown.size() == 1) && near(shown[0].points[1].x, 20) && near(shown[0].points[2].y, 10), "a new hitbox outlines the bone's image");

   const Animation& animation = project.spine.animations[0];
   const FrameMetadata frame = frameMetadata(project, animation, 2);
   const CellLayout cell = project.cellOf(&animation);
   check(
      (frame.events.size() == 1) && (frame.events[0].name == "hit") && (frame.events[0].value.intValue == 5),
      "a frame lists the events that fire on it"
   );
   check(
      (frame.hitboxes.size() == 1) && near(frame.hitboxes[0].points[0].x, cell.origin.x - 5 + 2) &&
         near(frame.hitboxes[0].points[0].y, cell.origin.y + 2.5),
      "hitboxes are placed in sprite pixels of the frame"
   );
   const FrameMetadata mirrored = mirroredMetadata(frame, cell.width);
   check(near(mirrored.hitboxes[0].points[0].x, cell.width - frame.hitboxes[0].points[0].x), "mirrored frames mirror their hitboxes");
   check(frameMetadata(project, animation, 1).events.empty(), "frames without events list none");

   SheetRow row;
   row.name = "punch";
   row.frames = {Image(cell.width, cell.height), Image(cell.width, cell.height)};
   row.durationsMs = {100, 100};
   row.cell = cell;
   row.metadata = {FrameMetadata{}, frame};
   const PackedSheet sheet = packRows({row});
   const auto aseprite = asepriteSheetJson({row}, sheet, "sheet.png");
   check(
      !aseprite["frames"]["punch 0.png"].contains("events") && (aseprite["frames"]["punch 1.png"]["events"][0]["name"] == "hit"),
      "the Aseprite JSON carries each frame's events"
   );
   check(aseprite["frames"]["punch 1.png"]["hitboxes"][0]["points"].size() == 4, "the Aseprite JSON carries each frame's hitboxes");
   const auto engine = engineAnimationsJson({row}, sheet, "sheet.png");
   check(engine["punch"]["frame_events"][1][0]["int"] == 5, "the engine JSON carries each frame's events");

   setKey(project.spine.animations[0].colors[slot], 0, Color{0, 1, 0, 1});
   removeHitbox(project, slot, "fist_hitbox");
   check(project.spine.rig.slots.size() == 1, "removing the only hitbox of a slot removes the slot");
   check(project.spine.animations[0].colors.empty() && (project.poses[0].pose.attachments.size() == 1), "its keys go with it");

   Project reordered = makeHitboxProject();
   addHitbox(reordered, 1);
   setKey(reordered.spine.animations.emplace_back().attachments[0], 0, AttachmentName("fist"));
   reordered.spine.rig.skins.push_back(Skin{"armour", {}});
   reordered.spine.rig.skins[0].set(0, RegionAttachment{.name = "fist", .path = "fist_armour"});
   reorderSlots(reordered, {1, 0});
   check(
      (reordered.spine.rig.slots[0].name == "fist_hitbox") && reordered.spine.animations[0].attachments.contains(1),
      "reordering the setup slots renumbers the keys"
   );
   check(reordered.spine.rig.resolveAttachment(1, "fist", 0)->path == "fist_armour", "reordering the setup slots keeps each skin's parts");

   Project rigged = makeHitboxProject();
   addHitbox(rigged, 1);
   Animation& tinted = rigged.spine.animations.emplace_back();
   setKey(tinted.colors[0], 0, Color{1, 0, 0, 1});
   setKey(tinted.colors[1], 0, Color{0, 0, 1, 1});
   deletePart(rigged, 0);
   check(
      (tinted.colors.size() == 1) && (tinted.colors.at(0).front().value == Color{0, 0, 1, 1}),
      "deleting a part in rig mode takes its colour keys along and keeps the others on their parts"
   );
}
// Properties offers every part of the selected bone to show or hide, and every image swap.
void testAttachmentKeys(const Check& check)
{
   Rig rig = makeTwoSlotRig();
   check(slotsToKeyAttachments(rig, -1).empty(), "with no bone selected, single-image parts are not offered");
   check(slotsToKeyAttachments(rig, 0) == std::vector<int>{0, 1}, "a selected bone's single-image parts can be keyed shown or hidden");
   RegionAttachment open = rig.slots[0].attachments.front();
   open.name = "back_open";
   rig.slots[0].attachments.push_back(open);
   check(slotsToKeyAttachments(rig, -1) == std::vector<int>{0}, "a part that swaps images is always offered");

   Animation animation;
   animation.colors[1] = {{4, Color{1, 0, 0, 1}, {}}};
   check(hasKeyOn(animation.colors, 1, 4), "a frame with a colour key shows it");
   check(!hasKeyOn(animation.colors, 1, 3) && !hasKeyOn(animation.colors, 0, 4), "frames and parts without a key show none");
}
}  // namespace

void testSlotKeys(const Check& check)
{
   testAttachmentKeys(check);
   testRenderingColorAndOrder(check);
   testBlendModes(check);
   testHitboxesFollowSway(check);
   testMixPlaysColorAndOrder(check);
   testDrawOrderMoves(check);
   testEventKeys(check);
   testSpineSlotTimelines(check);
   testTintBlackKeys(check);
   testHitboxes(check);
}
