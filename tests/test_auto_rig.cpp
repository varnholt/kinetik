// Tests for auto-rig: a first rig for a character drawing, from layer names, from a person's
// joints, or from the picture's shape, and the parts a flat picture is cut into.

#include <cmath>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/rig_building.h"
#include "motion/auto_rig.h"

namespace
{
DrawnLayer filledLayer(const std::string& name, int left, int top, int width, int height)
{
   DrawnLayer layer{name, Image(width, height), left, top};
   layer.image.clear({200, 150, 100, 255});
   return layer;
}

bool near(Vec2 a, Vec2 b, double tolerance = 0.5)
{
   return lengthOf(a - b) <= tolerance;
}

const ProposedBone* boneNamed(const RigProposal& proposal, const std::string& name)
{
   for (const ProposedBone& bone : proposal.bones)
   {
      if (bone.name == name)
      {
         return &bone;
      }
   }
   return nullptr;
}

std::string parentName(const Rig& rig, const std::string& bone)
{
   const int index = rig.findBone(bone);
   if ((index < 0) || (rig.bones[index].parent < 0))
   {
      return {};
   }
   return rig.bones[rig.bones[index].parent].name;
}

// A character drawn facing us, its left arm on the picture's right, named the ways artists do.
LayeredImage layeredCharacter()
{
   LayeredImage drawing;
   drawing.width = 200;
   drawing.height = 300;
   drawing.layers = {
      filledLayer("Leg L", 100, 180, 20, 60),
      filledLayer("shin_l", 100, 240, 20, 40),
      filledLayer("left foot", 100, 280, 30, 15),
      filledLayer("torso", 70, 80, 60, 100),
      filledLayer("head", 75, 20, 50, 60),
      filledLayer("hair", 80, 15, 40, 20),
      filledLayer("ArmR", 40, 85, 30, 15),
      filledLayer("forearm_r", 10, 85, 30, 15),
      filledLayer("hand_r", 0, 85, 10, 15),
   };
   return drawing;
}

void testLayerNames(const Check& check)
{
   const LayeredImage drawing = layeredCharacter();
   const RigProposal proposal = proposeFromLayers(drawing.layers);
   check(proposal.source == RigSource::LayerNames, "layered drawings are rigged by their layer names");
   const ProposedBone* forearm = boneNamed(proposal, "forearm_r");
   const ProposedBone* upperArm = boneNamed(proposal, "upper_arm_r");
   check((forearm != nullptr) && (upperArm != nullptr), "arm and forearm layers become arm bones");
   if ((forearm == nullptr) || (upperArm == nullptr))
   {
      return;
   }
   check(near(upperArm->start, {70, 92.5}), "the upper arm turns at the shoulder end of its layer");
   check(near(forearm->start, upperArm->end), "the forearm turns where the upper arm ends");

   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "auto_rig";
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   Project project = Project::create(folder / "hero.kinetik.json", "hero.json");
   importAndRig(project, drawing, proposal, "hero.psd");
   const Rig& rig = project.spine.rig;
   check(parentName(rig, "head") == "torso", "the head hangs on the torso");
   check(parentName(rig, "upper_arm_r") == "torso", "arms hang on the torso");
   check(parentName(rig, "forearm_r") == "upper_arm_r", "the forearm hangs on the upper arm");
   check(parentName(rig, "hand_r") == "forearm_r", "the hand hangs on the forearm");
   check(parentName(rig, "shin_l") == "thigh_l", "the shin hangs on the thigh");
   check(parentName(rig, "thigh_l") == "hip", "legs hang on the hip");
   check(limbEndConstraint(rig, rig.findBone("hand_r")) >= 0, "the hand gets IK");
   check(limbEndConstraint(rig, rig.findBone("foot_l")) >= 0, "the foot gets IK");
   const int hairSlot = rig.findSlot("hair");
   check((hairSlot >= 0) && (rig.bones[rig.slots[hairSlot].bone].name == "head"), "hair hangs on the head it lies on");
   const WorldPose world = setupWorldWithoutIk(rig);
   const Vec2 shoulder = world.bones[rig.findBone("upper_arm_r")].apply({0, 0});
   const Vec2 root = project.settings.layerSource.rootOnCanvas;
   check(near(shoulder, {70 - root.x, root.y - 92.5}), "the shoulder pivot is in place in the rig");
   check((rig.findBone("hair") < 0) && (rig.findBone("ArmR") < 0) && (rig.findBone("torso_2") < 0), "the layers' own bones are gone");
}

BodyFrame standingPerson()
{
   BodyFrame frame;
   auto put = [&](Joint joint, double x, double y) { frame[joint] = {{x, y}, 0.9}; };
   put(Joint::Nose, 100, 40);
   put(Joint::LeftShoulder, 130, 80);
   put(Joint::RightShoulder, 70, 80);
   put(Joint::LeftElbow, 140, 130);
   put(Joint::RightElbow, 60, 130);
   put(Joint::LeftWrist, 145, 175);
   put(Joint::RightWrist, 55, 175);
   put(Joint::LeftHip, 115, 180);
   put(Joint::RightHip, 85, 180);
   put(Joint::LeftKnee, 118, 240);
   put(Joint::RightKnee, 82, 240);
   put(Joint::LeftAnkle, 120, 290);
   put(Joint::RightAnkle, 80, 290);
   return frame;
}

void testJoints(const Check& check)
{
   const auto proposal = proposeFromJoints(standingPerson());
   check(proposal.has_value() && (proposal->source == RigSource::PoseModel), "a person's joints give a skeleton");
   if (!proposal)
   {
      return;
   }
   const char* standard[] = {
      "hip",
      "torso",
      "head",
      "upper_arm_l",
      "forearm_l",
      "hand_l",
      "upper_arm_r",
      "forearm_r",
      "hand_r",
      "thigh_l",
      "shin_l",
      "foot_l",
      "thigh_r",
      "shin_r",
      "foot_r"
   };
   bool hasAll = true;
   for (const char* name : standard)
   {
      hasAll = hasAll && (boneNamed(*proposal, name) != nullptr);
   }
   check(hasAll && (proposal->bones.size() == 15), "the standard skeleton: hip, torso, head, arms, hands, legs, feet");
   check(near(boneNamed(*proposal, "upper_arm_l")->start, {130, 80}), "the upper arm turns at the shoulder");
   check(near(boneNamed(*proposal, "forearm_l")->start, {140, 130}), "the forearm turns at the elbow");
   check(near(boneNamed(*proposal, "hand_l")->start, {145, 175}), "the hand turns at the wrist");
   check(near(boneNamed(*proposal, "shin_r")->start, {82, 240}), "the shin turns at the knee");
   check(near(boneNamed(*proposal, "foot_r")->start, {80, 290}), "the foot turns at the ankle");
   check(
      near(boneNamed(*proposal, "torso")->start, {100, 180}) && near(boneNamed(*proposal, "torso")->end, {100, 80}),
      "the torso runs from the middle of the hips to the neck"
   );
   check(boneNamed(*proposal, "hand_l")->isLimbEnd && boneNamed(*proposal, "foot_r")->isLimbEnd, "hands and feet are marked for IK");

   BodyFrame headless;
   check(!proposeFromJoints(headless).has_value(), "without shoulders and hips there is no person");
}

// A stick figure: a body, a head, arms and legs, with a background left empty.
Image stickFigure()
{
   Image picture(200, 300);
   picture.clear({0, 0, 0, 0});
   auto fillAround = [&](Vec2 a, Vec2 b, double radius)
   {
      for (int y = 0; y < picture.height; ++y)
      {
         for (int x = 0; x < picture.width; ++x)
         {
            const Vec2 p{x + 0.5, y + 0.5};
            const Vec2 along = b - a;
            const double t =
               std::clamp((((p.x - a.x) * along.x) + ((p.y - a.y) * along.y)) / ((along.x * along.x) + (along.y * along.y)), 0.0, 1.0);
            if (lengthOf(p - (a + (along * t))) <= radius)
            {
               picture.at(x, y) = {static_cast<uint8_t>(x), static_cast<uint8_t>(y), 77, 255};
            }
         }
      }
   };
   fillAround({100, 180}, {100, 80}, 22);
   fillAround({100, 70}, {100, 30}, 20);
   fillAround({130, 80}, {145, 175}, 7);
   fillAround({70, 80}, {55, 175}, 7);
   fillAround({115, 180}, {120, 295}, 9);
   fillAround({85, 180}, {80, 295}, 9);
   return picture;
}

void testCutting(const Check& check)
{
   const Image picture = stickFigure();
   const auto proposal = proposeFromJoints(standingPerson());
   if (!proposal)
   {
      return;
   }
   const LayeredImage cut = cutIntoParts(picture, *proposal);
   check(cut.layers.size() >= 10, "the picture is cut into a part per bone");
   Image covered(picture.width, picture.height);
   covered.clear({0, 0, 0, 0});
   bool keepsColours = true;
   int overlapping = 0;
   for (const DrawnLayer& layer : cut.layers)
   {
      for (int y = 0; y < layer.image.height; ++y)
      {
         for (int x = 0; x < layer.image.width; ++x)
         {
            const Rgba& p = layer.image.at(x, y);
            if (p.a == 0)
            {
               continue;
            }
            Rgba& target = covered.at(layer.left + x, layer.top + y);
            overlapping += (target.a > 0) ? 1 : 0;
            keepsColours = keepsColours && (p == picture.at(layer.left + x, layer.top + y));
            target = p;
         }
      }
   }
   check(covered.pixels == picture.pixels, "the parts together cover every drawn pixel, and nothing else");
   check(keepsColours, "parts keep the picture's colours");
   check(overlapping > 0, "parts overlap at the joints, so bending opens no gap");
}

void testShapeFallback(const Check& check)
{
   const Image picture = stickFigure();
   const RigProposal proposal = proposeForPicture(picture, nullptr, "built without the pose model");
   check(proposal.source == RigSource::Shape, "without the pose model the bones follow the shape");
   check(!proposal.note.empty(), "the artist is told why");
   check(proposal.bones.size() == 3, "a chain of bones along the shape");
   check(proposal.bones.front().start.y > proposal.bones.back().end.y, "an upright shape grows from the bottom up");
   check((proposal.bones[1].parent == 0) && (proposal.bones[2].parent == 1), "the bones form a chain");
   const LayeredImage cut = cutIntoParts(picture, proposal);
   check(cut.layers.size() == 3, "each bone gets a part of the picture");

   const RigProposal whole = withWholePicture(proposal, "hero", picture);
   check((whole.parts.size() == 1) && (whole.parts[0].part == "hero"), "the picture can stay whole on one bone");
}
}  // namespace

void testAutoRig(const Check& check)
{
   testLayerNames(check);
   testJoints(check);
   testCutting(check);
   testShapeFallback(check);
}
