// Tests for masks (Spine's clipping attachments): which parts a mask clips, the cut triangles the
// stage draws, clipped pixels in rendered frames, and the round trip through Spine JSON.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "core/clipping.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "io/spine_json.h"

namespace
{
constexpr int maskSlot = 0;
constexpr int pictureSlot = 1;
constexpr int afterSlot = 2;
const Rgba ink{200, 60, 40, 255};

bool near(double a, double b)
{
   return std::abs(a - b) <= 1e-6;
}

SlotData pictureSlotNamed(const std::string& name, Vec2 position, double size)
{
   SlotData slot;
   slot.name = name;
   slot.setupAttachment = name;
   RegionAttachment picture;
   picture.name = name;
   picture.position = position;
   picture.width = size;
   picture.height = size;
   slot.attachments.push_back(picture);
   return slot;
}

// A mask over the square from (0, 0) to (10, 10), clipping the big picture after it and ending
// there, then a small picture at (-15, -15) the mask no longer clips.
Rig maskedRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   SlotData mask;
   mask.name = "mask";
   mask.setupAttachment = "window";
   ClippingAttachment window;
   window.name = "window";
   for (const Vec2 corner : {Vec2{0, 0}, Vec2{10, 0}, Vec2{10, 10}, Vec2{0, 10}})
   {
      window.points.push_back({{0, corner, 1.0}});
   }
   window.endSlot = pictureSlot;
   mask.clippings.push_back(window);
   rig.slots.push_back(mask);
   rig.slots.push_back(pictureSlotNamed("picture", {0, 0}, 40));
   rig.slots.push_back(pictureSlotNamed("after", {-15, -15}, 4));
   return rig;
}

double area(const TexturedTriangle& t)
{
   const Vec2 a = t[1].position - t[0].position;
   const Vec2 b = t[2].position - t[0].position;
   return std::abs((a.x * b.y) - (a.y * b.x)) / 2;
}

void testWhatIsClipped(const Check& check)
{
   const Rig rig = maskedRig();
   const Pose pose = setupPose(rig);
   const std::vector<std::vector<Vec2>> clips = clipOutlines(rig, pose, solveWorld(rig, pose), {0, 1, 2});
   check(clips[pictureSlot].size() == 4, "a mask clips the part drawn after it");
   check(clips[afterSlot].empty(), "a mask stops after its end slot");

   Pose hidden = pose;
   hidden.attachments[maskSlot].reset();
   check(clipOutlines(rig, hidden, solveWorld(rig, hidden), {0, 1, 2})[pictureSlot].empty(), "a hidden mask clips nothing");
   check(clipOutlines(rig, pose, solveWorld(rig, pose), {1, 0, 2})[pictureSlot].empty(), "a mask clips only what is drawn after it");

   Pose moved = pose;
   moved.bones[0].position = {5, 0};
   check(near(clipOutlines(rig, moved, solveWorld(rig, moved), {0, 1, 2})[pictureSlot][1].x, 15), "the mask moves with its bone");

   const std::vector<Vec2> concave{{0, 0}, {10, 0}, {10, 10}, {5, 2}, {0, 10}};
   check(isInsideOutline(concave, {2, 4}) && !isInsideOutline(concave, {5, 6}), "points inside a notched outline are told apart");
}

void testClippedTriangles(const Check& check)
{
   const std::vector<Vec2> square{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
   const TexturedTriangle big{{{{-10, -10}, {0, 0}}, {{30, -10}, {1, 0}}, {{-10, 30}, {0, 1}}}};
   const std::vector<TexturedTriangle> cut = clippedTriangles(square, {big});
   double total = 0;
   bool isInside = true;
   for (const TexturedTriangle& t : cut)
   {
      total += area(t);
      for (const TexturedPoint& p : t)
      {
         isInside =
            isInside && (p.position.x >= -1e-9) && (p.position.x <= 10 + 1e-9) && (p.position.y >= -1e-9) && (p.position.y <= 10 + 1e-9);
      }
   }
   check(isInside && near(total, 100), "a triangle covering the mask is cut to the mask");
   bool isMapped = true;
   for (const TexturedTriangle& t : cut)
   {
      for (const TexturedPoint& p : t)
      {
         isMapped = isMapped && near(p.uv.x, (p.position.x + 10) / 40) && near(p.uv.y, (p.position.y + 10) / 40);
      }
   }
   check(isMapped, "the cut corners keep the image spots they showed");

   const std::vector<Vec2> notched{{0, 0}, {10, 0}, {10, 10}, {5, 2}, {0, 10}};
   double notchedTotal = 0;
   for (const TexturedTriangle& t : clippedTriangles(notched, {big}))
   {
      notchedTotal += area(t);
   }
   check(near(notchedTotal, 60), "a notched mask cuts away its notch");
   check(clippedTriangles({}, {big}).size() == 1, "no mask cuts nothing");
}

void testRendering(const Check& check)
{
   const Rig rig = maskedRig();
   Image picture(8, 8);
   for (Rgba& p : picture.pixels)
   {
      p = ink;
   }
   Image canvas(40, 40);
   RenderOptions options;
   options.view = Affine{1, 0, 0, -1, 20, 20};
   const Pose pose = setupPose(rig);
   renderPose(rig, pose, solveWorld(rig, pose), [&](const std::string&) { return &picture; }, options, canvas);
   check(canvas.at(25, 15).a == 255, "a masked part shows inside the mask");
   check((canvas.at(10, 10).a == 0) && (canvas.at(35, 30).a == 0), "a masked part is cut away outside the mask");
   check(canvas.at(5, 35).a == 255, "parts after the mask's end slot are drawn whole");

   const std::optional<CanvasBounds> bounds =
      drawnBounds(rig, pose, solveWorld(rig, pose), [&](const std::string&) { return &picture; }, options);
   check(bounds && near(bounds->maxX, 30) && near(bounds->minY, 10), "the drawn area of a masked part ends at the mask");
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = emptyTestFolder("clipping") / name;
   std::ofstream(path) << text;
   return path;
}

void testSpineFiles(const Check& check)
{
   const std::string json = R"({"skeleton": {"spine": "4.1.00"}, "bones": [{"name": "root"}, {"name": "arm", "parent": "root", "x": 5}],
   "slots": [{"name": "mask", "bone": "root", "attachment": "window"}, {"name": "body", "bone": "root"}, {"name": "hat", "bone": "root"}],
   "skins": [{"name": "default", "attachments": {"mask": {
      "window": {"type": "clipping", "end": "body", "vertexCount": 3, "vertices": [0, 0, 10.5, 0, 0, 10], "color": "ce3a3aff"},
      "bent": {"type": "clipping", "vertexCount": 3, "vertices": [1, 1, 0, 0, 1, 1, 1, 10, 0, 1, 2, 0, 0, 10, 0.5, 1, 0, 10, 0.5]}
   }}}]})";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("masked.json", json), {});
   const bool loads = loaded.ok && (loaded.document.rig.slots[0].clippings.size() == 2);
   check(loads, "a Spine file's masks load");
   if (!loads)
   {
      return;
   }
   const ClippingAttachment& window = loaded.document.rig.slots[0].clippings[0];
   check(
      (window.endSlot == 1) && (window.points.size() == 3) && near(window.points[1][0].position.x, 10.5), "a mask keeps its outline and end"
   );
   const ClippingAttachment& bent = loaded.document.rig.slots[0].clippings[1];
   check((bent.endSlot == -1) && (bent.points[0][0].bone == 1), "a mask following other bones keeps them");
   const std::vector<std::string> names = loaded.document.rig.attachmentNames(0);
   check(std::ranges::find(names, "window") != names.end(), "a mask can be picked like the slot's pictures");

   const OrderedJson saved = toSpineJson(loaded.document);
   const OrderedJson& entries = saved["skins"][0]["attachments"]["mask"];
   check(
      (entries["window"]["color"] == "ce3a3aff") && (entries["window"]["end"] == "body") && (entries["window"]["vertices"][2] == 10.5) &&
         (entries["bent"]["vertices"].size() == 19),
      "saving keeps masks as they were"
   );
   const SpineLoadResult again = loadSpineJson(writeTemporary("masked_saved.json", saved.dump()), {});
   check(again.ok && (again.document.rig.slots[0].clippings == loaded.document.rig.slots[0].clippings), "masks survive a save");
}
}  // namespace

void testClipping(const Check& check)
{
   testWhatIsClipped(check);
   testClippedTriangles(check);
   testRendering(check);
   testSpineFiles(check);
}
