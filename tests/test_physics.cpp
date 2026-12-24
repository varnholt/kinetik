// Tests for follow-through: bones that sway behind the movement and settle, simulated the same way
// every time, baked to keys, and read and written as Spine 4.2 physics constraints.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>

#include "check.h"
#include "core/animation_mixer.h"
#include "core/key_edits.h"
#include "core/physics.h"
#include "core/sway.h"
#include "io/spine_json.h"

namespace
{
constexpr int hairBone = 2;
constexpr int hairTip = 4;
constexpr double thirtyFps = 1000.0 / 30.0;

bool near(double a, double b, double tolerance = 1e-6)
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

// A head with a strand of hair of three bones hanging down from it.
Rig makeHairRig()
{
   Rig rig;
   rig.bones.push_back({"root", -1, {0, 0}, 0, {1, 1}, 0, ""});
   rig.bones.push_back({"head", 0, {0, 100}, 0, {1, 1}, 30, ""});
   rig.bones.push_back({"hair1", 1, {0, 0}, -90, {1, 1}, 20, ""});
   rig.bones.push_back({"hair2", 2, {20, 0}, 0, {1, 1}, 20, ""});
   rig.bones.push_back({"hair3", 3, {20, 0}, 0, {1, 1}, 20, ""});
   return rig;
}

// The head moves sideways in the first frames and then stands still.
Animation makeDash()
{
   Animation dash;
   dash.name = "dash";
   dash.frameCount = 60;
   dash.frameMilliseconds = thirtyFps;
   dash.loopMode = LoopMode::Once;
   setKey(dash.bones[1].translate, 0, Vec2{0, 0});
   setKey(dash.bones[1].translate, 6, Vec2{100, 0});
   return dash;
}

// The head bobs from side to side and back, as a loop.
Animation makeBob()
{
   Animation bob;
   bob.name = "bob";
   bob.frameCount = 24;
   bob.frameMilliseconds = thirtyFps;
   const std::vector<std::pair<int, double>> sideways{{0, 0.0}, {6, 40.0}, {12, 0.0}, {18, -40.0}, {24, 0.0}};
   for (const auto& [frame, x] : sideways)
   {
      setKey(bob.bones[1].translate, frame, Vec2{x, 0});
   }
   return bob;
}

// How far `bone` turns away from its keys on each frame.
std::vector<double> swayOf(const Rig& rig, const Animation& animation, int bone)
{
   const std::vector<Pose> poses = framePoses(rig, animation);
   std::vector<double> sway;
   for (int f = 0; f < animation.frameCount; ++f)
   {
      sway.push_back(poses[f].bones[bone].rotation - samplePose(rig, animation, f).bones[bone].rotation);
   }
   return sway;
}

double largest(const std::vector<double>& values)
{
   double result = 0;
   for (double v : values)
   {
      result = std::max(result, std::abs(v));
   }
   return result;
}

bool samePoses(const std::vector<Pose>& a, const std::vector<Pose>& b, double tolerance)
{
   if (a.size() != b.size())
   {
      return false;
   }
   for (size_t f = 0; f < a.size(); ++f)
   {
      for (size_t bone = 0; bone < a[f].bones.size(); ++bone)
      {
         const BoneLocal& x = a[f].bones[bone];
         const BoneLocal& y = b[f].bones[bone];
         const bool same = near(x.rotation, y.rotation, tolerance) && near(x.position.x, y.position.x, tolerance) &&
                           near(x.position.y, y.position.y, tolerance) && near(x.scale.x, y.scale.x, tolerance);
         if (!same)
         {
            return false;
         }
      }
   }
   return true;
}

void testSwaySettles(const Check& check)
{
   Rig rig = makeHairRig();
   const Animation dash = makeDash();
   check(framePoses(rig, dash).size() == 60, "every frame gets a pose");
   check(largest(swayOf(rig, dash, hairBone)) == 0.0, "without sway the frames are the keyed poses");

   check(makeSway(rig, hairBone, swayStyles().front()) == 3, "one click makes the whole strand sway");
   check(swayableBones(rig, 0).empty(), "the root bone never sways");
   const std::vector<double> sway = swayOf(rig, dash, hairBone);
   check(sway[0] == 0.0, "a once-only animation starts at rest");
   check(largest({sway.begin(), sway.begin() + 15}) > 5.0, "the hair swings behind when the head moves");
   check(std::abs(sway.back()) < 0.5, "the hair settles once the head stands still");
   const std::vector<double> tipSway = swayOf(rig, dash, hairTip);
   check(largest(tipSway) > 0.5, "the bones further down the strand swing too");

   PhysicsValue& stiff = rig.physicsConstraints[0].setup;
   const double settling = feelPosition(stiff, SwayFeel::Settling);
   setFeel(stiff, SwayFeel::Stiffness, 1.0);
   check(largest(swayOf(rig, dash, hairBone)) < largest(sway), "stiffer hair swings less");
   check(near(feelPosition(stiff, SwayFeel::Settling), settling), "stiffer hair still settles after as many swings");
   for (const SwaySlider& slider : swaySliders())
   {
      PhysicsValue value;
      setFeel(value, slider.feel, 0.3);
      check(near(feelPosition(value, slider.feel), 0.3), std::string("the ") + slider.label + " slider shows the value it set");
   }
   check(styleOf(rig.physicsConstraints[1]) == 0, "a strand remembers its style");
   check(styleOf(rig.physicsConstraints[0]) == -1, "tuned settings belong to no style");
}

void testSwayIsDeterministic(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles()[3]);
   const Animation bob = makeBob();
   const std::vector<Pose> first = framePoses(rig, bob);
   const std::vector<Pose> second = framePoses(rig, bob);
   check(samePoses(first, second, 0.0), "two renders of an animation with sway give identical frames");
   const Pose single = framePose(rig, bob, 29);
   check(samePoses({single}, {first[5]}, 0.0), "a single frame is the same as in the whole run, wrapped into the loop");
}

void testLoopPreroll(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   Animation bob = makeBob();
   const std::vector<double> sway = swayOf(rig, bob, hairBone);
   double largestStep = 0;
   for (size_t f = 0; f + 1 < sway.size(); ++f)
   {
      largestStep = std::max(largestStep, std::abs(sway[f + 1] - sway[f]));
   }
   check(std::abs(sway[0]) > 0.5, "a loop starts mid-swing, as it is after playing a while");
   check(std::abs(sway.front() - sway.back()) <= largestStep * 1.5, "the loop's end flows into its start");

   bob.loopMode = LoopMode::Once;
   check(swayOf(rig, bob, hairBone)[0] == 0.0, "a once-only animation does not play before it starts");
   bob.loopMode = LoopMode::PingPong;
   check(framePoses(rig, bob).size() == 24, "ping-pong animations sway as well");
}

void testBakeToKeys(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles()[2]);
   const Animation bob = makeBob();
   const std::vector<Pose> simulated = framePoses(rig, bob);
   Animation baked = bob;
   bakeSwayToKeys(rig, baked);
   check(!hasSway(rig, baked), "baking turns the physics off in that animation");
   check(hasSway(rig, bob), "other animations keep their sway");
   std::vector<Pose> keyed;
   for (int f = 0; f < baked.frameCount; ++f)
   {
      keyed.push_back(samplePose(rig, baked, f));
   }
   check(samePoses(keyed, simulated, 1e-9), "the baked keys hold exactly the simulated motion");
   check(samePoses(framePoses(rig, baked), simulated, 1e-9), "a baked animation plays as it did with physics");
   check(baked.bones.at(hairTip).rotate.back().frame == baked.frameCount, "a baked loop closes on its first frame");
}

// A Spine 4.2 skeleton with a swaying tail, a wind key on it and a global mix key.
const char* spinePhysicsJson = R"({
 "skeleton": { "spine": "4.2.22", "referenceScale": 50 },
 "bones": [
  { "name": "root" },
  { "name": "body", "parent": "root", "length": 40 },
  { "name": "tail", "parent": "body", "x": -10, "rotation": 180, "length": 30 }
 ],
 "slots": [],
 "physics": [
  { "name": "tail", "order": 0, "bone": "tail", "rotate": 1, "inertia": 0.5, "strength": 120, "damping": 0.9,
    "mass": 2, "windGlobal": true, "mixGlobal": true, "custom": "kept" }
 ],
 "animations": {
  "run": {
   "bones": { "body": { "translate": [ { "y": 0 }, { "time": 0.2, "y": 30 }, { "time": 0.4, "y": 0 } ] } },
   "physics": {
    "tail": { "wind": [ { "value": 10 }, { "time": 0.4, "value": 0 } ], "reset": [ { "time": 0.2 } ] },
    "": { "mix": [ { "value": 1 } ] }
   }
  }
 }
})";

void testSpineRoundTrip(const Check& check)
{
   const SpineLoadResult loaded = loadSpineJson(writeTemporary("physics.json", spinePhysicsJson), {});
   check(loaded.ok, "a Spine skeleton with physics loads");
   if (!loaded.ok)
   {
      return;
   }
   const Rig& rig = loaded.document.rig;
   check(rig.physicsConstraints.size() == 1, "its physics constraint is read");
   const PhysicsConstraintData& tail = rig.physicsConstraints.front();
   check(
      (tail.bone == 2) && near(tail.rotate, 1) && near(tail.setup.strength, 120) && near(tail.setup.mass, 2) && tail.isGlobal[4],
      "the constraint's settings are read"
   );
   check(near(rig.referenceScale, 50), "the reference scale is read");
   const Animation& run = loaded.document.animations.front();
   check(run.frameCount == 12, "physics keys count towards the animation's length");
   check(
      (run.physics.at(0).wind.size() == 2) && (run.physics.at(0).resets.size() == 1) && (run.physics.at(0).resets[0].frame == 6),
      "physics keys and resets are read"
   );
   check(run.physics.contains(allPhysicsConstraints), "keys for every constraint are read");
   check(hasSway(rig, run), "an existing Spine file with physics sways");
   check(largest(swayOf(rig, run, 2)) > 0.5, "the tail swings when the body moves");

   const OrderedJson saved = toSpineJson(loaded.document);
   check(saved["physics"][0]["custom"] == "kept", "fields Kinetik does not know survive a save");
   const SpineLoadResult again = loadSpineJson(writeTemporary("physics_saved.json", saved.dump()), {});
   check(again.ok, "the saved skeleton loads again");
   if (!again.ok)
   {
      return;
   }
   const Animation& runAgain = again.document.animations.front();
   check(again.document.rig.physicsConstraints.front().setup == tail.setup, "physics settings survive a save");
   check(
      runAgain.physics.at(0).wind[1].value == 0.0 && (runAgain.physics.at(0).resets.size() == 1) &&
         (runAgain.physics.at(0).resets[0].frame == 6),
      "physics keys survive a save"
   );
   check(samePoses(framePoses(again.document.rig, runAgain), framePoses(rig, run), 1e-9), "the sway is the same after a save");
   const PhysicsConstraintData& tailAgain = again.document.rig.physicsConstraints.front();
   check((tailAgain.order == tail.order) && (tailAgain.fps == tail.fps), "the constraint's order and fps survive a save");

   SpineDocument made;
   made.rig = makeHairRig();
   makeSway(made.rig, hairBone, swayStyles()[1]);
   made.animations.push_back(makeBob());
   bakeSwayToKeys(made.rig, made.animations.back());
   const OrderedJson written = toSpineJson(made);
   check(written["skeleton"]["spine"].get<std::string>() >= "4.2", "a skeleton with physics is written as Spine 4.2");
   check(written["physics"].size() == 3, "every swaying bone is written as a physics constraint");
   check(written["animations"]["bob"]["physics"]["hair1_sway"]["mix"][0]["value"] == 0.0, "a baked animation turns its physics off");
}

// Two strands of hair on one head: the head lists them, each is tuned on its own.
void testStrandsBelow(const Check& check)
{
   Rig rig = makeHairRig();
   rig.bones.push_back({"braid1", 1, {10, 0}, -90, {1, 1}, 20, ""});
   rig.bones.push_back({"braid2", 5, {20, 0}, 0, {1, 1}, 20, ""});
   constexpr int braid = 5;
   makeSway(rig, hairBone, swayStyles().front());
   makeSway(rig, braid, swayStyles().front());
   check((swayingStrandsBelow(rig, 1) == std::vector<int>{hairBone, braid}), "a head lists the strands that sway below it");
   check(swayingStrandsBelow(rig, hairBone).empty(), "the bones of a swaying strand are not strands of their own");
   std::vector<Animation> animations{makeBob()};
   removeSway(rig, animations, braid);
   check((swayingStrandsBelow(rig, 1) == std::vector<int>{hairBone}), "stopping one strand leaves the other swaying");
}

void testRemovingSway(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   std::vector<Animation> animations{makeBob()};
   animations[0].physics[2].mix = {{0, 0.5, {}}};
   removeSway(rig, animations, hairBone + 1);
   check(rig.physicsConstraints.size() == 1, "removing the sway from a bone removes it from the bones below it");
   check(animations[0].physics.empty(), "the keys of removed constraints go too");
   removeSway(rig, animations, hairBone);
   check(!hasSway(rig, animations[0]), "without constraints nothing sways");
}

// The mix preview and mix exports show the sway the animation has on its own.
void testMixPlaysSway(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   const std::vector<Animation> animations{makeDash()};
   constexpr int frame = 5;
   const double seconds = frame * thirtyFps / 1000.0;
   const Pose mixed = mixTracks(rig, animations, {{{{0, 0.2}}, 1.0}}, seconds);
   const double swaying = framePose(rig, animations[0], frame).bones[hairBone].rotation;
   check(near(mixed.bones[hairBone].rotation, swaying), "the mix shows the hair swaying");
   check(!near(swaying, samplePose(rig, animations[0], frame).bones[hairBone].rotation), "the sway differs from the keys");
}

// An animation that holds the head at `x` all the time.
Animation makeHold(const std::string& name, double x)
{
   Animation hold;
   hold.name = name;
   hold.frameCount = 12;
   hold.frameMilliseconds = thirtyFps;
   setKey(hold.bones[1].translate, 0, Vec2{x, 0});
   return hold;
}

// As in a game, the sway follows the mixed movement: a crossfade between two still poses moves the
// head, and the hair swings behind it, carried on into the next animation.
void testMixSwaysOnTheMixedMovement(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   const std::vector<Animation> animations{makeHold("left", 0), makeHold("right", 100)};
   check(largest(swayOf(rig, animations[0], hairBone)) < 1e-6, "a still pose alone does not sway");
   const std::vector<MixTrack> leftThenRight{{{{0, 0.2}, {1, 0.2}}, 1.0}};
   const double afterFade = playthroughSeconds(animations[0]) + 0.25;
   const Pose mixed = mixTracks(rig, animations, leftThenRight, afterFade);
   const double keyed = samplePose(rig, animations[1], 0).bones[hairBone].rotation;
   check(std::abs(mixed.bones[hairBone].rotation - keyed) > 1.0, "the hair swings behind the crossfade");

   MixPlayer player(rig, animations, leftThenRight);
   player.poseAt(afterFade);
   constexpr double nextRound = 0.05;
   const double carried = player.poseAt(nextRound).bones[hairBone].rotation;
   const double fromRest = mixTracks(rig, animations, leftThenRight, nextRound).bones[hairBone].rotation;
   check(std::abs(carried - fromRest) > 1.0, "the sway carries on when the mix starts over");
   check(samePoses({MixPlayer(rig, animations, leftThenRight).poseAt(afterFade)}, {mixed}, 0.0), "the same mix time gives the same pose");
}

// A pin the tip of the strand aims at with IK; the strand above it sways.
Rig makePinnedHairRig()
{
   Rig rig = makeHairRig();
   rig.bones.push_back({"pin", 0, {40, 30}, 0, {1, 1}, 0, ""});
   IkConstraintData aim;
   aim.name = "aim";
   aim.bones = {hairTip};
   aim.target = static_cast<int>(rig.bones.size()) - 1;
   aim.order = rig.nextConstraintOrder();
   rig.ikConstraints.push_back(aim);
   makeSway(rig, hairBone, swayStyles().front());
   return rig;
}

// How far (radians) the tip of the strand points away from the pin.
double aimError(const Rig& rig, const Pose& pose)
{
   const WorldPose world = solveWorld(rig, pose);
   const Affine& tip = world.bones[hairTip];
   const Vec2 toPin = world.origin(static_cast<int>(rig.bones.size()) - 1) - world.origin(hairTip);
   const double pointing = std::atan2(tip.c, tip.a);
   return std::abs(std::remainder(std::atan2(toPin.y, toPin.x) - pointing, 2.0 * std::numbers::pi));
}

// Physics runs in its place among the constraints, as in Spine: a sway made in Kinetik runs after
// all IK, so IK does not pull the swayed bones back; one ordered before an IK constraint is
// followed by it.
void testPhysicsRunsInSpineOrder(const Check& check)
{
   Rig rig = makePinnedHairRig();
   const Animation dash = makeDash();
   constexpr int frame = 8;
   check(rig.physicsConstraints.front().order > rig.ikConstraints.front().order, "a new sway runs after the IK");
   const Pose swayed = framePose(rig, dash, frame);
   check(aimError(rig, swayed) > 0.01, "the sway after IK moves the aimed tip along with the strand");
   check(aimError(rig, samplePose(rig, dash, frame)) < 1e-6, "without the sway the IK aims the tip at the pin");

   rig.ikConstraints.front().order = rig.nextConstraintOrder();
   check(aimError(rig, framePose(rig, dash, frame)) < 1e-6, "an IK constraint after the sway aims the tip again");
}

// Spine works the sway out in steps of 1 / fps of each constraint.
void testPhysicsStepFollowsFps(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   const Animation dash = makeDash();
   const std::vector<double> sixty = swayOf(rig, dash, hairBone);
   for (PhysicsConstraintData& data : rig.physicsConstraints)
   {
      data.fps = 30;
   }
   const std::vector<double> thirty = swayOf(rig, dash, hairBone);
   check(largest(thirty) > 5.0, "a sway at 30 steps a second still swings");
   check(std::abs(largest(thirty) - largest(sixty)) > 1e-3, "fewer steps a second change the sway, as in Spine");
   check(swayOf(rig, dash, hairBone) == thirty, "the same fps gives the same sway every time");
}

// Physics keys are edited in the dopesheet like any other keys.
void testPhysicsKeysAreEditable(const Check& check)
{
   Rig rig = makeHairRig();
   makeSway(rig, hairBone, swayStyles().front());
   Animation dash = makeDash();
   setKey(dash.physics[0].wind, 4, 20.0);
   setKey(dash.physics[0].resets, 10, PhysicsReset{});
   setKey(dash.physics[allPhysicsConstraints].mix, 2, 0.5);
   const std::vector<KeyRef> keys = allKeys(dash);
   const KeyRef wind{Channel::PhysicsWind, 0, 4};
   const KeyRef reset{Channel::PhysicsReset, 0, 10};
   const KeyRef mix{Channel::PhysicsMix, allPhysicsConstraints, 2};
   check(
      std::ranges::count(keys, wind) + std::ranges::count(keys, reset) + std::ranges::count(keys, mix) == 3,
      "physics keys and resets are keys of the animation"
   );
   check(keysOnFrame(dash, 10) == KeySelection{reset}, "a reset shows on its frame");

   const KeySelection moved = moveSelectedKeys(dash, {wind, reset}, 3);
   check((moved == KeySelection{{Channel::PhysicsWind, 0, 7}, {Channel::PhysicsReset, 0, 13}}), "physics keys move like others");
   check((dash.physics.at(0).wind.front().frame == 7) && near(dash.physics.at(0).wind.front().value, 20), "a moved key keeps its value");

   const KeyClipboard copied = copyKeys(dash, moved);
   const KeySelection pasted = pasteKeys(dash, copied, 20, std::nullopt);
   check(
      pasted.size() == 2 && (dash.physics.at(0).wind.size() == 2) && (dash.physics.at(0).resets.size() == 2), "physics keys copy and paste"
   );

   deleteKeys(dash, pasted);
   check((dash.physics.at(0).wind.size() == 1) && (dash.physics.at(0).resets.size() == 1), "deleting physics keys leaves the others");
   deleteKeys(dash, keysOfSelectedChannels(dash, {mix}));
   check(!dash.physics.contains(allPhysicsConstraints), "deleting the last physics keys removes their timelines");
}
}  // namespace

void testPhysics(const Check& check)
{
   testMixPlaysSway(check);
   testMixSwaysOnTheMixedMovement(check);
   testPhysicsRunsInSpineOrder(check);
   testPhysicsStepFollowsFps(check);
   testPhysicsKeysAreEditable(check);
   testSwaySettles(check);
   testSwayIsDeterministic(check);
   testLoopPreroll(check);
   testBakeToKeys(check);
   testSpineRoundTrip(check);
   testRemovingSway(check);
   testStrandsBelow(check);
}
