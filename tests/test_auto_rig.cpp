// Tests for auto-rig: a first rig for a character drawing, from layer names, from a person's
// joints, or from the picture's shape, and the parts a flat picture is cut into.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/rig_building.h"
#include "motion/auto_rig.h"
#include "motion/pose_detector.h"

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
   check(hasAll, "the standard skeleton: hip, torso, head, arms, hands, legs, feet");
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

// Paints a stroke with round ends from `a` to `b`.
void paintStroke(Image& picture, Vec2 a, Vec2 b, double radius, Rgba colour)
{
   const Vec2 along = b - a;
   const double lengthSquared = std::max(1e-9, (along.x * along.x) + (along.y * along.y));
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const Vec2 p{x + 0.5, y + 0.5};
         const double t = std::clamp((((p.x - a.x) * along.x) + ((p.y - a.y) * along.y)) / lengthSquared, 0.0, 1.0);
         if (lengthOf(p - (a + (along * t))) <= radius)
         {
            picture.at(x, y) = colour;
         }
      }
   }
}

void paintEllipse(Image& picture, Vec2 centre, double radiusX, double radiusY, Rgba colour)
{
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const double dx = (x + 0.5 - centre.x) / radiusX;
         const double dy = (y + 0.5 - centre.y) / radiusY;
         if ((dx * dx) + (dy * dy) <= 1)
         {
            picture.at(x, y) = colour;
         }
      }
   }
}

// Rows from `top` to `bottom`, from `topLeft`..`topRight` widening to `bottomLeft`..`bottomRight`.
void paintTrapezoid(Image& picture, int top, int bottom, Vec2 topSpan, Vec2 bottomSpan, Rgba colour)
{
   for (int y = top; y <= bottom; ++y)
   {
      const double t = static_cast<double>(y - top) / std::max(1, bottom - top);
      const double left = topSpan.x + ((bottomSpan.x - topSpan.x) * t);
      const double right = topSpan.y + ((bottomSpan.y - topSpan.y) * t);
      for (int x = static_cast<int>(left); x <= static_cast<int>(right); ++x)
      {
         picture.at(x, y) = colour;
      }
   }
}

Image emptyPicture(int width, int height)
{
   Image picture(width, height);
   picture.clear({0, 0, 0, 0});
   return picture;
}

constexpr Rgba skin{240, 200, 160, 255};
constexpr Rgba hairColour{90, 50, 20, 255};
constexpr Rgba shirt{60, 110, 200, 255};
constexpr Rgba trousers{50, 50, 90, 255};
constexpr Rgba dress{200, 60, 120, 255};
constexpr Rgba sleeves{220, 120, 100, 255};

// Sticks along the joints a person was found with: a body, a head, arms and legs.
void paintLimbs(Image& picture, const BodyFrame& joints, Rgba arms, Rgba legs)
{
   auto at = [&](Joint joint) { return joints[joint].position; };
   for (const auto& [a, b] :
        {std::pair{Joint::LeftShoulder, Joint::LeftElbow},
         std::pair{Joint::LeftElbow, Joint::LeftWrist},
         std::pair{Joint::RightShoulder, Joint::RightElbow},
         std::pair{Joint::RightElbow, Joint::RightWrist}})
   {
      paintStroke(picture, at(a), at(b), 7, arms);
   }
   for (const auto& [a, b] :
        {std::pair{Joint::LeftHip, Joint::LeftKnee},
         std::pair{Joint::LeftKnee, Joint::LeftAnkle},
         std::pair{Joint::RightHip, Joint::RightKnee},
         std::pair{Joint::RightKnee, Joint::RightAnkle}})
   {
      paintStroke(picture, at(a), at(b), 9, legs);
   }
}

// A stick figure: a body, a head, arms and legs, with a background left empty.
Image stickFigure()
{
   Image picture = emptyPicture(200, 300);
   auto paint = [&](Vec2 a, Vec2 b, double radius)
   {
      const Vec2 along = b - a;
      for (int y = 0; y < picture.height; ++y)
      {
         for (int x = 0; x < picture.width; ++x)
         {
            const Vec2 p{x + 0.5, y + 0.5};
            const double t =
               std::clamp((((p.x - a.x) * along.x) + ((p.y - a.y) * along.y)) / ((along.x * along.x) + (along.y * along.y)), 0.0, 1.0);
            if (lengthOf(p - (a + (along * t))) <= radius)
            {
               picture.at(x, y) = {static_cast<uint8_t>(x), static_cast<uint8_t>(y), 77, 255};
            }
         }
      }
   };
   paint({100, 180}, {100, 80}, 22);
   paint({100, 70}, {100, 30}, 20);
   paint({130, 80}, {145, 175}, 7);
   paint({70, 80}, {55, 175}, 7);
   paint({115, 180}, {120, 295}, 9);
   paint({85, 180}, {80, 295}, 9);
   return picture;
}

// How many pixels of `colour` the cut part `name` holds.
int pixelsOf(const LayeredImage& cut, const std::string& name, Rgba colour)
{
   int count = 0;
   for (const DrawnLayer& layer : cut.layers)
   {
      if (layer.name == name)
      {
         count += static_cast<int>(std::ranges::count(layer.image.pixels, colour));
      }
   }
   return count;
}

int pixelsOf(const Image& picture, Rgba colour)
{
   return static_cast<int>(std::ranges::count(picture.pixels, colour));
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
   // A worm: one long shape, nothing like a person.
   Image picture = emptyPicture(200, 300);
   paintStroke(picture, {100, 280}, {110, 40}, 18, skin);
   const RigProposal proposal = proposeForPicture(picture, nullptr, "built without the pose model");
   check(proposal.source == RigSource::Shape, "a shape that is no person gets bones along its middle");
   check(!proposal.note.empty(), "the artist is told why");
   check(proposal.bones.size() == 3, "a chain of bones along the shape");
   check(proposal.bones.front().start.y > proposal.bones.back().end.y, "an upright shape grows from the bottom up");
   check((proposal.bones[1].parent == 0) && (proposal.bones[2].parent == 1), "the bones form a chain");
   const LayeredImage cut = cutIntoParts(picture, proposal);
   check(cut.layers.size() == 3, "each bone gets a part of the picture");

   const RigProposal whole = withWholePicture(proposal, "hero", picture);
   check((whole.parts.size() == 1) && (whole.parts[0].part == "hero"), "the picture can stay whole on one bone");
}

// A detector that always answers the same joints, as the pose model would for one picture.
class FixedDetector : public PoseDetector
{
public:
   explicit FixedDetector(BodyFrame joints) : _joints(joints)
   {
   }

   BodyFrame detect(const Image&) override
   {
      return _joints;
   }

private:
   BodyFrame _joints;
};

// A plain figure as an artist blocks one out: boxes for the body, the legs and the arms, which
// hang a little apart from the body, and an oval head. The pose model does not take it for a person.
Image blockFigure()
{
   Image picture = emptyPicture(256, 384);
   auto box = [&](int left, int top, int right, int bottom, Rgba colour)
   {
      for (int y = top; y < bottom; ++y)
      {
         for (int x = left; x < right; ++x)
         {
            picture.at(x, y) = colour;
         }
      }
   };
   box(70, 115, 96, 230, sleeves);
   box(160, 115, 186, 230, sleeves);
   box(102, 228, 126, 370, trousers);
   box(130, 228, 154, 370, trousers);
   box(98, 110, 158, 230, shirt);
   paintEllipse(picture, {128, 74}, 35, 34, skin);
   return picture;
}

// Every drawn pixel of the cut part lies between `left` and `right`.
bool liesBetween(const LayeredImage& cut, const std::string& name, int left, int right)
{
   bool found = false;
   for (const DrawnLayer& layer : cut.layers)
   {
      if (layer.name != name)
      {
         continue;
      }
      for (int y = 0; y < layer.image.height; ++y)
      {
         for (int x = 0; x < layer.image.width; ++x)
         {
            if (layer.image.at(x, y).a == 0)
            {
               continue;
            }
            found = true;
            if ((layer.left + x < left) || (layer.left + x > right))
            {
               return false;
            }
         }
      }
   }
   return found;
}

void testPlainFigure(const Check& check)
{
   const Image picture = blockFigure();
   FixedDetector nobody{BodyFrame{}};
   const RigProposal proposal = proposeForPicture(picture, &nobody, {});
   check(proposal.source == RigSource::Outline, "a plain figure the pose model misses is read from its outline");
   check(!proposal.note.empty(), "the artist is told the pose model found no person");
   const char* limbs[] = {"thigh_l", "shin_l", "foot_l", "thigh_r", "shin_r", "upper_arm_l", "forearm_l", "hand_l", "upper_arm_r", "head"};
   bool hasAll = true;
   for (const char* name : limbs)
   {
      hasAll = hasAll && (boneNamed(proposal, name) != nullptr);
   }
   check(hasAll, "the figure gets a humanoid skeleton: legs, arms, head");
   const LayeredImage cut = cutIntoParts(picture, proposal);
   // Facing us: the character's left leg and arm are on the picture's right.
   check(liesBetween(cut, "thigh_l", 128, 160) && liesBetween(cut, "shin_l", 128, 160), "the left leg is cut on its own");
   check(liesBetween(cut, "thigh_r", 96, 128) && liesBetween(cut, "shin_r", 96, 128), "the right leg is cut on its own");
   check(liesBetween(cut, "forearm_l", 158, 186) && liesBetween(cut, "forearm_r", 70, 98), "each forearm is cut from its own arm");

   const RigProposal withoutModel = proposeForPicture(picture, nullptr, "built without the pose model");
   check(withoutModel.source == RigSource::Outline, "without the pose model a figure is still read from its outline");
}

// A girl with long hair hanging past her shoulders, over the arms.
void testLongHair(const Check& check)
{
   const BodyFrame joints = standingPerson();
   Image picture = emptyPicture(200, 300);
   paintStroke(picture, {100, 90}, {100, 170}, 24, shirt);
   paintLimbs(picture, joints, skin, trousers);
   paintEllipse(picture, {100, 38}, 27, 25, hairColour);
   paintStroke(picture, {76, 40}, {74, 130}, 7, hairColour);
   paintStroke(picture, {124, 40}, {126, 130}, 7, hairColour);
   paintEllipse(picture, {100, 50}, 18, 22, skin);
   const auto proposal = proposeFromJoints(joints);
   if (!proposal)
   {
      return;
   }
   const LayeredImage cut = cutIntoParts(picture, *proposal);
   const int hairInArms = pixelsOf(cut, "upper_arm_l", hairColour) + pixelsOf(cut, "upper_arm_r", hairColour);
   check(hairInArms == 0, "long hair is not cut into the upper arms");
   check(pixelsOf(cut, "head", hairColour) == pixelsOf(picture, hairColour), "all the hair moves with the head");
   check(pixelsOf(cut, "upper_arm_l", skin) > 0, "the arms keep their own pixels");
}

// A dress whose skirt spans both thighs, with the legs showing below the hem.
void testSkirt(const Check& check)
{
   const BodyFrame joints = standingPerson();
   Image picture = emptyPicture(200, 300);
   paintLimbs(picture, joints, skin, skin);
   paintStroke(picture, {100, 90}, {100, 160}, 22, dress);
   paintTrapezoid(picture, 150, 225, {76, 124}, {56, 144}, dress);
   paintEllipse(picture, {100, 45}, 20, 24, skin);
   const auto proposal = proposeFromJoints(joints);
   if (!proposal)
   {
      return;
   }
   const LayeredImage cut = cutIntoParts(picture, *proposal);
   int dressOnLegs = 0;
   for (const char* leg : {"thigh_l", "thigh_r", "shin_l", "shin_r"})
   {
      dressOnLegs += pixelsOf(cut, leg, dress);
   }
   check(dressOnLegs == 0, "a skirt is not cut into the thighs");
   check(pixelsOf(cut, "torso", dress) == pixelsOf(picture, dress), "the whole skirt moves with the hips");
   check((pixelsOf(cut, "shin_l", skin) > 0) && (pixelsOf(cut, "shin_r", skin) > 0), "the legs below the hem still move with the legs");

   // Trousers keep the legs apart: each leg moves on its own.
   Image trousered = emptyPicture(200, 300);
   paintLimbs(trousered, joints, skin, trousers);
   paintStroke(trousered, {100, 90}, {100, 175}, 22, shirt);
   const LayeredImage trouserCut = cutIntoParts(trousered, *proposal);
   check(
      (pixelsOf(trouserCut, "thigh_l", trousers) > 0) && (pixelsOf(trouserCut, "thigh_r", trousers) > 0),
      "trousers still move with the thighs"
   );
}

// In a jump the arms go up beside the head; they pass behind the face, not over it.
void testDrawOrder(const Check& check)
{
   BodyFrame jump = standingPerson();
   jump[Joint::LeftElbow] = {{150, 40}, 0.9};
   jump[Joint::RightElbow] = {{50, 40}, 0.9};
   jump[Joint::LeftWrist] = {{125, 5}, 0.9};
   jump[Joint::RightWrist] = {{75, 5}, 0.9};
   const auto proposal = proposeFromJoints(jump);
   if (!proposal)
   {
      return;
   }
   Image picture = emptyPicture(200, 300);
   paintStroke(picture, {100, 90}, {100, 170}, 22, shirt);
   paintLimbs(picture, jump, sleeves, trousers);
   paintEllipse(picture, {100, 45}, 20, 24, skin);

   const auto folder = emptyTestFolder("auto_rig_draw_order");
   Project project = Project::create(folder / "jump.kinetik.json", "jump.json");
   importAndRig(project, cutIntoParts(picture, *proposal), *proposal, "jump.png");
   const Rig& rig = project.spine.rig;
   const int head = rig.findSlot("head");
   bool isBehind = head >= 0;
   for (const char* arm : {"upper_arm_l", "forearm_l", "hand_l", "upper_arm_r", "forearm_r", "hand_r"})
   {
      const int slot = rig.findSlot(arm);
      isBehind = isBehind && (slot >= 0) && (slot < head);
   }
   check(isBehind, "the arms draw behind the head");
   check(rig.findSlot("torso") < rig.findSlot("upper_arm_l"), "the arms still draw in front of the body");
}

// A big-headed character: the pose model finds the body but puts the hands on the cheeks.
void testChibi(const Check& check)
{
   Image picture = emptyPicture(200, 260);
   paintStroke(picture, {92, 172}, {90, 235}, 7, trousers);
   paintStroke(picture, {108, 172}, {110, 235}, 7, trousers);
   paintStroke(picture, {100, 125}, {100, 170}, 18, shirt);
   paintStroke(picture, {85, 128}, {62, 170}, 6, sleeves);
   paintStroke(picture, {115, 128}, {138, 170}, 6, sleeves);
   paintEllipse(picture, {100, 70}, 55, 50, skin);

   BodyFrame found;
   auto put = [&](Joint joint, double x, double y) { found[joint] = {{x, y}, 0.8}; };
   put(Joint::Nose, 100, 80);
   put(Joint::LeftShoulder, 125, 118);
   put(Joint::RightShoulder, 75, 118);
   put(Joint::LeftElbow, 140, 100);
   put(Joint::RightElbow, 60, 100);
   put(Joint::LeftWrist, 125, 95);
   put(Joint::RightWrist, 75, 95);
   put(Joint::LeftHip, 108, 180);
   put(Joint::RightHip, 92, 180);
   put(Joint::LeftKnee, 109, 205);
   put(Joint::RightKnee, 91, 205);
   put(Joint::LeftAnkle, 110, 232);
   put(Joint::RightAnkle, 90, 232);
   FixedDetector detector{found};
   const RigProposal proposal = proposeForPicture(picture, &detector, {});
   check(proposal.source == RigSource::PoseModel, "the pose model's person is kept");
   bool armsOnArms = true;
   for (const char* bone : {"forearm_l", "hand_l", "forearm_r", "hand_r"})
   {
      const ProposedBone* joint = boneNamed(proposal, bone);
      armsOnArms =
         armsOnArms && (joint != nullptr) && (picture.at(static_cast<int>(joint->start.x), static_cast<int>(joint->start.y)) == sleeves);
   }
   check(armsOnArms, "on a big-headed character the elbows and wrists land on the arms, not the face");
   const ProposedBone* hand = boneNamed(proposal, "hand_l");
   check((hand != nullptr) && (hand->start.x > 100), "the left arm stays on the character's left");
   check(near(boneNamed(proposal, "thigh_l")->start, {108, 180}), "the rest of the pose model's person stays");
}
}  // namespace

void testAutoRig(const Check& check)
{
   testLayerNames(check);
   testJoints(check);
   testCutting(check);
   testShapeFallback(check);
   testPlainFigure(check);
   testLongHair(check);
   testSkirt(check);
   testDrawOrder(check);
   testChibi(check);
}
