// Tests for sequence pictures (Spine 4.2's sequence attachments): image names, how keys play the
// images, the images posed and rendered frames show, and the round trip through Spine JSON.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "check.h"
#include "core/animation_mixer.h"
#include "core/mesh_binding.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "core/sequence_building.h"
#include "core/slot_edits.h"
#include "io/spine_json.h"
#include "io/spine_skeleton_file.h"

namespace
{
constexpr int coinSlot = 0;
constexpr int imageCount = 4;

// A coin whose picture plays four images, "coin01" to "coin04".
Rig coinRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   SlotData slot;
   slot.name = "coin";
   slot.setupAttachment = "coin";
   RegionAttachment coin;
   coin.name = "coin";
   coin.width = 10;
   coin.height = 10;
   coin.sequence = Sequence{.count = imageCount, .start = 1, .digits = 2, .setupIndex = 1};
   slot.attachments.push_back(coin);
   rig.slots.push_back(slot);
   return rig;
}

const DeformTarget coinTarget{defaultSkinName, coinSlot, "coin"};

void testNamesAndModes(const Check& check)
{
   check(sequenceImageName("coin", {.count = 5, .start = 1, .digits = 2}, 0) == "coin01", "sequence images are numbered from the start");
   check(
      sequenceImageName("fx/spark", {.count = 12, .start = 0, .digits = 0}, 11) == "fx/spark11", "numbers without digits are not padded"
   );
   check(coinRig().slots[0].attachments[0].imageName() == "coin02", "a sequence picture shows its setup image without animation");

   const std::vector<std::string> names = coinRig().imageNames();
   check((names.size() == imageCount) && (names.front() == "coin01") && (names.back() == "coin04"), "every image of a sequence is loaded");

   auto at = [](SequenceMode mode, int index, double frames) { return sequenceIndexAt({mode, index, 2}, imageCount, frames); };
   check(at(SequenceMode::Hold, 2, 9) == 2, "hold keeps its image");
   check((at(SequenceMode::Loop, 0, 3) == 1) && (at(SequenceMode::Loop, 0, 8) == 0), "loop plays the images round, each for its frames");
   check(at(SequenceMode::Once, 0, 100) == 3, "once stops at the last image");
   check((at(SequenceMode::PingPong, 0, 6) == 3) && (at(SequenceMode::PingPong, 0, 8) == 2), "ping-pong turns at the last image");
   check((at(SequenceMode::OnceReverse, 0, 0) == 3) && (at(SequenceMode::OnceReverse, 0, 10) == 0), "once backwards plays down and stops");
   check(at(SequenceMode::LoopReverse, 0, 2) == 2, "loop backwards plays down");
   check(at(SequenceMode::PingPongReverse, 0, 0) == 3, "ping-pong backwards starts at the end");
}

void testPosesAndFrames(const Check& check)
{
   const Rig rig = coinRig();
   Animation spin;
   setKey(spin.sequences[coinTarget], 2, SequenceKey{SequenceMode::Loop, 0, 2});
   const RegionAttachment& coin = rig.slots[0].attachments[0];
   check(poseImageOf(rig, samplePose(rig, spin, 1), coinSlot, defaultSkin, coin) == "coin02", "before the first key the setup image shows");
   check(poseImageOf(rig, samplePose(rig, spin, 7), coinSlot, defaultSkin, coin) == "coin03", "a playing key reaches later images");

   std::map<std::string, Image> images;
   for (int i = 0; i < imageCount; ++i)
   {
      Image image(4, 4);
      for (Rgba& p : image.pixels)
      {
         p = {static_cast<uint8_t>(50 * (i + 1)), 0, 0, 255};
      }
      images[coin.imageNameAt(i)] = image;
   }
   Image canvas(20, 20);
   RenderOptions options;
   options.view = Affine{1, 0, 0, -1, 10, 10};
   const Pose pose = samplePose(rig, spin, 7);
   renderPose(rig, pose, solveWorld(rig, pose), [&](const std::string& name) { return &images.at(name); }, options, canvas);
   check(canvas.at(10, 10).r == 150, "a rendered frame shows the image the keys reached");
}

// An animation of `frames` frames at 10 per second that holds the coin on image `index`.
Animation holdingImage(int index, int frames = 10)
{
   Animation animation;
   animation.frameCount = frames;
   animation.frameMilliseconds = 100;
   setKey(animation.sequences[coinTarget], 0, SequenceKey{SequenceMode::Hold, index, 1});
   return animation;
}

int mixedImage(const Rig& rig, const std::vector<Animation>& animations, const std::vector<MixTrack>& tracks, double seconds)
{
   const Pose pose = mixTracks(rig, animations, tracks, seconds);
   const auto index = pose.sequenceIndices.find(coinTarget);
   return (index != pose.sequenceIndices.end()) ? index->second : rig.slots[0].attachments[0].sequence->setupIndex;
}

void testMixPreview(const Check& check)
{
   const Rig rig = coinRig();
   Animation still;
   still.frameCount = 10;
   still.frameMilliseconds = 100;
   const std::vector<Animation> animations{holdingImage(3), holdingImage(0), still};
   const std::vector<MixTrack> spinThenStop{{{{0, 0.4}, {1, 0.4}}, 1.0}};
   check(mixedImage(rig, animations, spinThenStop, 1.1) == 3, "early in a crossfade the mix preview shows the old image");
   check(mixedImage(rig, animations, spinThenStop, 1.3) == 0, "late in a crossfade it shows the new one");
   const std::vector<MixTrack> layered{{{{2, 0.2}}, 1.0}, {{{0, 0.2}}, 1.0}};
   check(mixedImage(rig, animations, layered, 0.5) == 3, "a higher track shows its sequence image over the track below");
   const std::vector<MixTrack> faint{{{{2, 0.2}}, 1.0}, {{{0, 0.2}}, 0.25}};
   check(mixedImage(rig, animations, faint, 0.5) == 1, "a faint track leaves the image below");
}

void testPartEdits(const Check& check)
{
   Project project;
   project.spine.rig = coinRig();
   project.spine.animations.push_back(holdingImage(3));
   const std::map<DeformTarget, Keys<SequenceKey>>& keys = project.spine.animations[0].sequences;
   SlotData shadow;
   shadow.name = "shadow";
   insertSlot(project, 0, shadow);
   const DeformTarget moved{defaultSkinName, 1, "coin"};
   check(keys.contains(moved) && (keys.size() == 1), "a part put behind the coin moves its sequence keys along");
   removeSlot(project, 0);
   check(keys.contains(coinTarget) && (keys.size() == 1), "deleting a part below moves them back");
   deletePart(project, coinSlot);
   check(project.spine.animations[0].sequences.empty(), "deleting the coin takes its sequence keys along");
}

std::filesystem::path writeTemporary(const std::string& name, const std::string& text)
{
   const auto path = emptyTestFolder("sequences") / name;
   std::ofstream(path) << text;
   return path;
}

void testSpineFiles(const Check& check)
{
   const std::string json = R"({"skeleton": {"spine": "4.2.00"}, "bones": [{"name": "root"}],
   "slots": [{"name": "coin", "bone": "root", "attachment": "coin"}],
   "skins": [{"name": "default", "attachments": {"coin": {"coin": {"width": 10, "height": 10, "path": "fx/coin",
      "sequence": {"count": 4, "digits": 2, "setup": 1}}}}}],
   "animations": {"spin": {"attachments": {"default": {"coin": {"coin": {"sequence": [
      {"mode": "loop", "delay": 0.1}, {"time": 0.5, "index": 2}
   ]}}}}}}})";
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("coin.json", json), {});
   const bool loads = loaded.ok && loaded.document.rig.slots[0].attachments[0].sequence.has_value();
   check(loads, "a Spine file's sequence pictures load");
   if (!loads)
   {
      return;
   }
   const Sequence& sequence = *loaded.document.rig.slots[0].attachments[0].sequence;
   check(
      (sequence.count == 4) && (sequence.start == 1) && (sequence.digits == 2) && (sequence.setupIndex == 1),
      "a sequence keeps its numbering"
   );
   check(loaded.document.rig.slots[0].attachments[0].imageName() == "fx/coin02", "its images are named after its path");
   const Animation& spin = loaded.document.animations.at(0);
   const bool hasKeys = spin.sequences.contains(coinTarget) && (spin.sequences.at(coinTarget).size() == 2);
   check(hasKeys && (spin.sequences.at(coinTarget)[0].value.mode == SequenceMode::Loop), "its keys load with how they play");

   const OrderedJson saved = toSpineJson(loaded.document);
   const OrderedJson& keys = saved["animations"]["spin"]["attachments"]["default"]["coin"]["coin"]["sequence"];
   check(
      (keys.size() == 2) && (keys[0]["mode"] == "loop") && (std::abs(keys[0]["delay"].get<double>() - 0.1) < 1e-6) &&
         (keys[1]["index"] == 2) && !keys[1].contains("mode"),
      "saving writes the keys as Spine reads them"
   );
   const OrderedJson& written = saved["skins"][0]["attachments"]["coin"]["coin"]["sequence"];
   check(
      (written["count"] == 4) && (written["digits"] == 2) && (written["setup"] == 1) && !written.contains("start"),
      "saving keeps the numbering"
   );
}

Image filled(int width, int height, uint8_t red)
{
   Image image(width, height);
   image.clear({red, 0, 0, 255});
   return image;
}

// A part "mouth" switching between pictures of these widths, as Photoshop and Aseprite layers come in.
Project switchingProject(const std::vector<std::pair<std::string, int>>& pictures)
{
   Project project;
   project.spine.rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   SlotData slot;
   slot.name = "mouth";
   slot.setupAttachment = pictures[1].first;
   Animation talk;
   talk.frameCount = 10;
   for (size_t i = 0; i < pictures.size(); ++i)
   {
      const auto& [name, width] = pictures[i];
      project.setImage(name, filled(width, 4, static_cast<uint8_t>(50 * (i + 1))));
      RegionAttachment picture;
      picture.name = name;
      picture.width = width;
      picture.height = 4;
      picture.position = {width / 2.0, 0};
      slot.attachments.push_back(picture);
      setKey(talk.attachments[0], static_cast<int>(i) * 3, AttachmentName(name));
   }
   project.spine.rig.slots.push_back(slot);
   project.spine.animations.push_back(talk);
   return project;
}

Image renderedFrame(const Project& project, double frame)
{
   const Rig& rig = project.spine.rig;
   Image canvas(40, 20);
   RenderOptions options;
   options.view = Affine{1, 0, 0, -1, 10, 10};
   const Pose pose = samplePose(rig, project.spine.animations[0], frame);
   renderPose(rig, pose, solveWorld(rig, pose), [&](const std::string& name) { return project.image(name); }, options, canvas);
   return canvas;
}

void testMakingSequences(const Check& check)
{
   check(
      numberedNames({"flame_10", "flame_2", "hat", "flame_1"}) == std::vector<std::string>({"flame_1", "flame_2", "flame_10"}),
      "numbered pictures are found in the order of their numbers"
   );
   // The same sizes and running numbers use the images as they are; other ones get copies.
   for (const auto& pictures :
        {std::vector<std::pair<std::string, int>>{{"lip_1", 8}, {"lip_2", 8}, {"lip_3", 8}},
         std::vector<std::pair<std::string, int>>{{"lip", 6}, {"lip_2", 12}, {"lip_5", 20}}})
   {
      Project project = switchingProject(pictures);
      std::vector<Image> before;
      for (int frame = 0; frame < 10; ++frame)
      {
         before.push_back(renderedFrame(project, frame));
      }
      const auto made = makeSequence(project, 0, numberedPictures(project.spine.rig, 0));
      const SlotData& slot = project.spine.rig.slots[0];
      check(made && (*made == "lip") && (slot.attachments.size() == 1), "numbered pictures become one sequence picture");
      if (!made)
      {
         return;
      }
      check((slot.setupAttachment == "lip") && (slot.attachments[0].sequence->setupIndex == 1), "its setup image is the one shown before");
      bool isSame = true;
      for (int frame = 0; frame < 10; ++frame)
      {
         isSame = isSame && (renderedFrame(project, frame).pixels == before[frame].pixels);
      }
      check(isSame, "every frame of the animation looks as before");
      for (const char* file : {"lip.json", "lip.skel"})
      {
         const auto path = emptyTestFolder("sequences") / file;
         std::string error;
         saveSpineSkeleton(project.spine, path, error);
         const SpineLoadResult again = loadSpineSkeleton(path, {});
         const bool isBack = again.ok && !again.document.rig.slots.empty() && !again.document.rig.slots[0].attachments.empty();
         check(
            isBack && (again.document.rig.slots[0].attachments[0].sequence == slot.attachments[0].sequence),
            std::string("it comes back from ") + file
         );
      }
   }

   Project project = switchingProject({{"lip_1", 8}, {"lip_2", 8}});
   project.spine.rig.skins.push_back({"red", {{0, project.spine.rig.slots[0].attachments[0]}}, {}});
   check(!makeSequence(project, 0, {"lip_1", "lip_2"}), "pictures a skin replaces stay single");

   Project empty;
   const auto added = addSequencePart(empty, {{"fire_02", filled(10, 10, 100)}, {"fire_01", filled(6, 10, 50)}}, {0, 0});
   check(added && (empty.spine.rig.slots[*added].attachments[0].imageName() == "fire_01"), "numbered files become a part that plays them");
   check(!addSequencePart(empty, {{"fire", filled(4, 4, 1)}, {"ice", filled(4, 4, 1)}}, {0, 0}), "files of different names do not");
   if (added)
   {
      const DeformTarget fire{defaultSkinName, *added, "fire"};
      empty.spine.animations.resize(2);
      check(!firstKeyInEveryAnimation(empty, fire), "a new sequence has no keys");
      playInEveryAnimation(empty, fire, {SequenceMode::Loop, 0, 2});
      const auto first = firstKeyInEveryAnimation(empty, fire);
      check(first && (first->mode == SequenceMode::Loop), "it can be set to play in every animation at once");
   }
}
}  // namespace

void testSequences(const Check& check)
{
   testNamesAndModes(check);
   testPosesAndFrames(check);
   testMixPreview(check);
   testPartEdits(check);
   testMakingSequences(check);
   testSpineFiles(check);
}
