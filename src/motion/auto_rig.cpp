#include "motion/auto_rig.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>

#include "core/layer_import.h"
#include "core/rig_building.h"
#include "motion/figure_outline.h"
#include "motion/pose_detector.h"

namespace
{
constexpr double minimumConfidence = 0.3;
constexpr double hipBoneShare = 0.15;     // of the torso: the short bone the torso and legs hang on
constexpr double handShare = 0.35;        // of the forearm, when the hand's tip is not seen
constexpr double footShare = 0.25;        // of the shin, when the toes are not seen
constexpr double headAboveNose = 0.8;     // of the neck to the nose, when the top of the head is not seen
constexpr double headWithoutFace = 0.35;  // of the torso, when the face is not seen
constexpr double overlapShare = 0.02;     // of the picture's size: how far parts reach over a joint
constexpr double jointReachShare = 0.35;  // of the shorter bone: how near to the joint parts overlap
constexpr int shapeBones = 3;
constexpr size_t maximumCutParts = 64;     // one bit each
constexpr int patchTolerance = 40;         // per colour channel: pixels this alike form one patch
constexpr double hairOnHeadShare = 0.2;    // of a patch's pixels nearest the head, for it to be hair
constexpr double hairAboveNeck = 0.25;     // of the head: how far above the neck hair reaches
constexpr double hemCover = 0.95;          // of the line between the thighs, covered by a skirt
constexpr double boneThroughPatch = 0.25;  // of a bone's length: it runs through a patch it holds

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b)
{
   const Vec2 along = b - a;
   const double lengthSquared = (along.x * along.x) + (along.y * along.y);
   double t = 0;
   if (lengthSquared > 0)
   {
      t = std::clamp((((p.x - a.x) * along.x) + ((p.y - a.y) * along.y)) / lengthSquared, 0.0, 1.0);
   }
   return lengthOf(p - (a + (along * t)));
}

Vec2 middle(Vec2 a, Vec2 b)
{
   return (a + b) * 0.5;
}

// ---- Joints of a person ----

class JointReader
{
public:
   explicit JointReader(const BodyFrame& frame) : _frame(frame)
   {
   }

   std::optional<Vec2> operator()(Joint joint) const
   {
      const JointSample& sample = _frame[joint];
      if (sample.confidence < minimumConfidence)
      {
         return std::nullopt;
      }
      return sample.position;
   }

private:
   const BodyFrame& _frame;
};

int addProposedBone(RigProposal& proposal, std::string name, int parent, Vec2 start, Vec2 end, bool carriesPart = true)
{
   proposal.bones.push_back({.name = name, .parent = parent, .start = start, .end = end});
   const int index = static_cast<int>(proposal.bones.size()) - 1;
   if (carriesPart)
   {
      proposal.parts.push_back({std::move(name), index});
   }
   return index;
}

struct LimbJoints
{
   Joint top;
   Joint middle;
   Joint end;
   Joint toe;  // Joint::Count: none
};

void addLimb(
   RigProposal& proposal,
   const JointReader& read,
   const LimbJoints& joints,
   int parent,
   const std::array<std::string, 3>& names,
   double endShare,
   bool endPointsDown
)
{
   const auto top = read(joints.top);
   const auto bend = read(joints.middle);
   const auto end = read(joints.end);
   if (!top || !bend || !end)
   {
      return;
   }
   Vec2 tip = *end + ((*end - *bend) * endShare);
   if (endPointsDown)
   {
      tip = *end + Vec2{0, lengthOf(*end - *bend) * endShare};
   }
   if (joints.toe != Joint::Count)
   {
      if (const auto toe = read(joints.toe))
      {
         tip = *toe;
      }
   }
   const int upper = addProposedBone(proposal, names[0], parent, *top, *bend);
   const int lower = addProposedBone(proposal, names[1], upper, *bend, *end);
   const int last = addProposedBone(proposal, names[2], lower, *end, tip);
   proposal.bones[last].isLimbEnd = true;
}

// ---- Layer names ----

enum class PartKind
{
   Other,
   Torso,
   Head,
   UpperArm,
   Forearm,
   Hand,
   Thigh,
   Shin,
   Foot
};

enum class Side
{
   None,
   Left,
   Right
};

// "LeftForearm", "arm_L", "upper arm r" -> lower case words.
std::vector<std::string> wordsOf(const std::string& name)
{
   std::vector<std::string> words;
   std::string word;
   auto finish = [&]
   {
      if (!word.empty())
      {
         words.push_back(word);
         word.clear();
      }
   };
   for (size_t i = 0; i < name.size(); ++i)
   {
      const auto c = static_cast<unsigned char>(name[i]);
      if (!std::isalnum(c))
      {
         finish();
         continue;
      }
      const bool startsWord = std::isupper(c) && (i > 0) && std::islower(static_cast<unsigned char>(name[i - 1]));
      if (startsWord)
      {
         finish();
      }
      word += static_cast<char>(std::tolower(c));
   }
   finish();
   return words;
}

bool hasWord(const std::vector<std::string>& words, std::initializer_list<const char*> wanted)
{
   return std::ranges::any_of(
      words, [&](const std::string& w) { return std::ranges::any_of(wanted, [&](const char* x) { return w == x; }); }
   );
}

PartKind kindOf(const std::vector<std::string>& words)
{
   const bool isLower = hasWord(words, {"lower", "fore", "low", "bottom"});
   if (hasWord(words, {"hand", "hands", "fist", "palm", "glove", "fingers"}))
   {
      return PartKind::Hand;
   }
   if (hasWord(words, {"foot", "feet", "shoe", "boot", "toes"}))
   {
      return PartKind::Foot;
   }
   if (hasWord(words, {"forearm", "lowerarm", "elbow"}) || (isLower && hasWord(words, {"arm"})))
   {
      return PartKind::Forearm;
   }
   if (hasWord(words, {"shin", "calf", "lowerleg", "knee"}) || (isLower && hasWord(words, {"leg"})))
   {
      return PartKind::Shin;
   }
   if (hasWord(words, {"arm", "upperarm", "bicep", "biceps", "sleeve"}))
   {
      return PartKind::UpperArm;
   }
   if (hasWord(words, {"leg", "thigh", "upperleg"}))
   {
      return PartKind::Thigh;
   }
   if (hasWord(words, {"head", "face", "skull"}))
   {
      return PartKind::Head;
   }
   if (hasWord(words, {"torso", "body", "chest", "trunk", "spine", "belly", "pelvis", "hips", "hip", "waist", "shirt"}))
   {
      return PartKind::Torso;
   }
   return PartKind::Other;
}

Side sideOf(const std::vector<std::string>& words)
{
   if (hasWord(words, {"l", "left", "lft"}))
   {
      return Side::Left;
   }
   if (hasWord(words, {"r", "right", "rgt"}))
   {
      return Side::Right;
   }
   return Side::None;
}

Vec2 centreOf(const DrawnLayer& layer)
{
   return {layer.left + (layer.image.width / 2.0), layer.top + (layer.image.height / 2.0)};
}

bool contains(const DrawnLayer& layer, Vec2 p)
{
   return (p.x >= layer.left) && (p.x <= layer.left + layer.image.width) && (p.y >= layer.top) && (p.y <= layer.top + layer.image.height);
}

// The two ends of a part's longer side, through its middle.
std::pair<Vec2, Vec2> longAxisOf(const DrawnLayer& layer)
{
   const Vec2 c = centreOf(layer);
   if (layer.image.height >= layer.image.width)
   {
      return {{c.x, static_cast<double>(layer.top)}, {c.x, static_cast<double>(layer.top + layer.image.height)}};
   }
   return {{static_cast<double>(layer.left), c.y}, {static_cast<double>(layer.left + layer.image.width), c.y}};
}

// The pivot (the end nearest to `joint`) and the tip of a limb part.
std::pair<Vec2, Vec2> limbFrom(const DrawnLayer& layer, Vec2 joint)
{
   const auto [a, b] = longAxisOf(layer);
   return (lengthOf(a - joint) <= lengthOf(b - joint)) ? std::pair{a, b} : std::pair{b, a};
}

struct NamedLayer
{
   const DrawnLayer* layer = nullptr;
   PartKind kind = PartKind::Other;
   Side side = Side::None;
};

std::string sideSuffix(Side side)
{
   return (side == Side::Left) ? "_l" : "_r";
}

// ---- Shape ----

struct OpaqueBox
{
   int left = 0;
   int top = 0;
   int right = -1;  // inclusive
   int bottom = -1;

   bool isEmpty() const
   {
      return right < left;
   }
};

OpaqueBox opaqueBoxOf(const Image& picture)
{
   OpaqueBox box{picture.width, picture.height, -1, -1};
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         if (picture.at(x, y).a > 0)
         {
            box.left = std::min(box.left, x);
            box.top = std::min(box.top, y);
            box.right = std::max(box.right, x);
            box.bottom = std::max(box.bottom, y);
         }
      }
   }
   return box;
}

// The middle of the drawn pixels across the shape at `along` (a row when upright, else a column).
Vec2 middleAcross(const Image& picture, const OpaqueBox& box, bool isUpright, double along)
{
   const int band = std::max(1, (isUpright ? (box.bottom - box.top) : (box.right - box.left)) / 12);
   const int centre = static_cast<int>(std::lround(along));
   double sum = 0;
   int count = 0;
   for (int a = centre - band; a <= centre + band; ++a)
   {
      for (int across = (isUpright ? box.left : box.top); across <= (isUpright ? box.right : box.bottom); ++across)
      {
         const int x = isUpright ? across : a;
         const int y = isUpright ? a : across;
         if ((x >= 0) && (y >= 0) && (x < picture.width) && (y < picture.height) && (picture.at(x, y).a > 0))
         {
            sum += across;
            ++count;
         }
      }
   }
   const double mid = (count > 0) ? (sum / count) : (isUpright ? (box.left + box.right) / 2.0 : (box.top + box.bottom) / 2.0);
   return isUpright ? Vec2{mid, along} : Vec2{along, mid};
}

Image onWhite(const Image& picture)
{
   Image flat = picture;
   for (Rgba& p : flat.pixels)
   {
      auto over = [&](uint8_t c) { return static_cast<uint8_t>(((c * p.a) + (255 * (255 - p.a))) / 255); };
      p = {over(p.r), over(p.g), over(p.b), 255};
   }
   return flat;
}

// ---- Cutting ----

std::vector<int> partBonesOf(const RigProposal& proposal)
{
   std::vector<int> bones;
   for (const PartOnBone& part : proposal.parts)
   {
      bones.push_back(part.bone);
   }
   return bones;
}

// Where two part bones meet, when they do: a parent's child starts at the joint.
std::optional<Vec2> jointBetween(const RigProposal& proposal, int a, int b)
{
   const ProposedBone& boneA = proposal.bones[a];
   const ProposedBone& boneB = proposal.bones[b];
   if (boneA.parent == b)
   {
      return boneA.start;
   }
   if (boneB.parent == a)
   {
      return boneB.start;
   }
   return std::nullopt;
}

// ---- Patches of one colour ----

// Drawn pixels of about the same colour that touch, by patch per pixel; -1 where nothing is drawn.
struct Patches
{
   std::vector<int> ofPixel;
   int count = 0;

   int at(const Image& picture, Vec2 p) const
   {
      const int x = static_cast<int>(std::floor(p.x));
      const int y = static_cast<int>(std::floor(p.y));
      if ((x < 0) || (y < 0) || (x >= picture.width) || (y >= picture.height))
      {
         return -1;
      }
      return ofPixel[static_cast<size_t>(y) * picture.width + x];
   }
};

bool isAlike(const Rgba& a, const Rgba& b)
{
   auto apart = [](uint8_t u, uint8_t v) { return std::abs(static_cast<int>(u) - static_cast<int>(v)); };
   return std::max({apart(a.r, b.r), apart(a.g, b.g), apart(a.b, b.b), apart(a.a, b.a)}) <= patchTolerance;
}

Patches colourPatches(const Image& picture)
{
   Patches patches;
   patches.ofPixel.assign(picture.pixels.size(), -1);
   std::vector<std::pair<int, int>> open;
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const size_t index = static_cast<size_t>(y) * picture.width + x;
         if ((picture.pixels[index].a == 0) || (patches.ofPixel[index] >= 0))
         {
            continue;
         }
         const Rgba seed = picture.pixels[index];
         const int patch = patches.count++;
         patches.ofPixel[index] = patch;
         open.push_back({x, y});
         while (!open.empty())
         {
            const auto [px, py] = open.back();
            open.pop_back();
            for (const auto [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
            {
               const int nx = px + dx;
               const int ny = py + dy;
               if ((nx < 0) || (ny < 0) || (nx >= picture.width) || (ny >= picture.height))
               {
                  continue;
               }
               const size_t next = static_cast<size_t>(ny) * picture.width + nx;
               const Rgba& colour = picture.pixels[next];
               if ((colour.a > 0) && (patches.ofPixel[next] < 0) && isAlike(colour, seed))
               {
                  patches.ofPixel[next] = patch;
                  open.push_back({nx, ny});
               }
            }
         }
      }
   }
   return patches;
}

// ---- Keeping clothes and hair together ----

// The cut part on the bone of that name, or -1.
int partOnBone(const RigProposal& proposal, const std::vector<int>& bones, const std::string& name)
{
   for (size_t i = 0; i < bones.size(); ++i)
   {
      if (proposal.bones[bones[i]].name == name)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

bool namedOneOf(const ProposedBone& bone, std::initializer_list<const char*> names)
{
   return std::ranges::any_of(names, [&](const char* name) { return bone.name == name; });
}

// A patch of colour belongs to the limbs whose bones run through it for a good part of their
// length: a pixel of the shirt that lies nearer the arm than the body still goes with the body.
// Patches no bone runs through, and those in `kept`, stay with the nearest bone.
void keepPatchesOnTheirBones(
   const Image& picture,
   const RigProposal& proposal,
   const std::vector<int>& bones,
   const Patches& patches,
   const std::set<int>& kept,
   std::vector<int>& owner
)
{
   std::vector<std::set<int>> through(patches.count);
   for (size_t part = 0; part < bones.size(); ++part)
   {
      const ProposedBone& bone = proposal.bones[bones[part]];
      const int steps = std::max(1, static_cast<int>(std::ceil(lengthOf(bone.end - bone.start))));
      std::map<int, int> stepsIn;
      for (int i = 0; i <= steps; ++i)
      {
         const int patch = patches.at(picture, bone.start + ((bone.end - bone.start) * (static_cast<double>(i) / steps)));
         if (patch >= 0)
         {
            ++stepsIn[patch];
         }
      }
      for (const auto& [patch, count] : stepsIn)
      {
         if (count >= (steps + 1) * boneThroughPatch)
         {
            through[patch].insert(static_cast<int>(part));
         }
      }
   }
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const size_t index = static_cast<size_t>(y) * picture.width + x;
         const int patch = patches.ofPixel[index];
         if ((patch < 0) || kept.contains(patch) || through[patch].empty() || through[patch].contains(owner[index]))
         {
            continue;
         }
         const Vec2 p{x + 0.5, y + 0.5};
         double nearest = std::numeric_limits<double>::max();
         for (const int part : through[patch])
         {
            const ProposedBone& bone = proposal.bones[bones[part]];
            const double distance = distanceToSegment(p, bone.start, bone.end);
            if (distance < nearest)
            {
               nearest = distance;
               owner[index] = part;
            }
         }
      }
   }
}

// Hair hangs from the head: a patch that reaches well above the neck, much of it nearest the head,
// goes with the head, also where it lies beside the arms or the body. Patches that hold an elbow, a
// wrist, a knee or the hips are the body itself (a figure drawn in one colour), not hair.
// Returns the hair's patches.
std::set<int> keepHairOnHead(
   const Image& picture,
   const RigProposal& proposal,
   const std::vector<int>& bones,
   const Patches& patches,
   std::vector<int>& owner
)
{
   const int head = partOnBone(proposal, bones, "head");
   if (head < 0)
   {
      return {};
   }
   const ProposedBone& headBone = proposal.bones[bones[head]];
   const Vec2 axis = headBone.end - headBone.start;
   const double lengthSquared = (axis.x * axis.x) + (axis.y * axis.y);
   if (lengthSquared <= 0)
   {
      return {};
   }
   std::set<int> body;
   for (const ProposedBone& bone : proposal.bones)
   {
      if (namedOneOf(bone, {"torso", "forearm_l", "forearm_r", "hand_l", "hand_r", "shin_l", "shin_r"}))
      {
         body.insert(patches.at(picture, bone.start));
      }
   }

   struct Tally
   {
      int pixels = 0;
      int nearestHead = 0;
      double reach = std::numeric_limits<double>::lowest();  // up the head, in head lengths from the neck
   };
   std::vector<Tally> tallies(patches.count);
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const size_t index = static_cast<size_t>(y) * picture.width + x;
         const int patch = patches.ofPixel[index];
         if (patch < 0)
         {
            continue;
         }
         const Vec2 fromNeck = Vec2{x + 0.5, y + 0.5} - headBone.start;
         Tally& tally = tallies[patch];
         ++tally.pixels;
         tally.nearestHead += (owner[index] == head) ? 1 : 0;
         tally.reach = std::max(tally.reach, ((fromNeck.x * axis.x) + (fromNeck.y * axis.y)) / lengthSquared);
      }
   }
   auto isHair = [&](int patch)
   {
      const Tally& tally = tallies[patch];
      return !body.contains(patch) && (tally.reach >= hairAboveNeck) && (tally.nearestHead >= tally.pixels * hairOnHeadShare);
   };
   std::set<int> hair;
   for (int patch = 0; patch < patches.count; ++patch)
   {
      if (isHair(patch))
      {
         hair.insert(patch);
      }
   }
   for (size_t index = 0; index < owner.size(); ++index)
   {
      if (hair.contains(patches.ofPixel[index]))
      {
         owner[index] = head;
      }
   }
   return hair;
}

// A skirt or coat hem spans both legs: the patch that covers the line between the thighs goes
// with the torso, which turns at the hips, instead of being torn apart by the thighs. Not when the
// patch reaches both ankles too: that is a figure drawn in one colour, legs together.
void keepHemOnHips(
   const Image& picture,
   const RigProposal& proposal,
   const std::vector<int>& bones,
   const Patches& patches,
   std::vector<int>& owner
)
{
   const int torso = partOnBone(proposal, bones, "torso");
   const int thighLeft = partOnBone(proposal, bones, "thigh_l");
   const int thighRight = partOnBone(proposal, bones, "thigh_r");
   if ((torso < 0) || (thighLeft < 0) || (thighRight < 0))
   {
      return;
   }
   const ProposedBone& left = proposal.bones[bones[thighLeft]];
   const ProposedBone& right = proposal.bones[bones[thighRight]];
   const Vec2 from = middle(left.start, left.end);
   const Vec2 to = middle(right.start, right.end);
   const int samples = std::max(1, static_cast<int>(std::lround(lengthOf(to - from))));
   std::map<int, int> covered;
   for (int i = 0; i <= samples; ++i)
   {
      const int patch = patches.at(picture, from + ((to - from) * (static_cast<double>(i) / samples)));
      if (patch < 0)
      {
         return;  // the legs stand apart there
      }
      ++covered[patch];
   }
   const auto widest = std::ranges::max_element(covered, {}, [](const auto& entry) { return entry.second; });
   if (widest->second < (samples + 1) * hemCover)
   {
      return;
   }
   const int hem = widest->first;
   int anklesCovered = 0;
   for (const ProposedBone& bone : proposal.bones)
   {
      if (namedOneOf(bone, {"foot_l", "foot_r"}) && (patches.at(picture, bone.start) == hem))
      {
         ++anklesCovered;
      }
   }
   if (anklesCovered == 2)
   {
      return;
   }
   std::set<int> legParts;
   for (size_t i = 0; i < bones.size(); ++i)
   {
      if (namedOneOf(proposal.bones[bones[i]], {"thigh_l", "thigh_r", "shin_l", "shin_r", "foot_l", "foot_r"}))
      {
         legParts.insert(static_cast<int>(i));
      }
   }
   for (size_t index = 0; index < owner.size(); ++index)
   {
      if ((patches.ofPixel[index] == hem) && legParts.contains(owner[index]))
      {
         owner[index] = torso;
      }
   }
}

int slotShowing(const Rig& rig, const std::string& imageName)
{
   for (size_t s = 0; s < rig.slots.size(); ++s)
   {
      for (const RegionAttachment& attachment : rig.slots[s].attachments)
      {
         if (attachment.imageName() == imageName)
         {
            return static_cast<int>(s);
         }
      }
   }
   return -1;
}
}  // namespace

std::optional<RigProposal> proposeFromJoints(const BodyFrame& joints)
{
   const JointReader read(joints);
   const auto leftShoulder = read(Joint::LeftShoulder);
   const auto rightShoulder = read(Joint::RightShoulder);
   const auto leftHip = read(Joint::LeftHip);
   const auto rightHip = read(Joint::RightHip);
   if (!leftShoulder || !rightShoulder || !leftHip || !rightHip)
   {
      return std::nullopt;
   }
   const Vec2 neck = read(Joint::Neck).value_or(middle(*leftShoulder, *rightShoulder));
   const Vec2 hips = read(Joint::HipCentre).value_or(middle(*leftHip, *rightHip));
   Vec2 headTop = neck + ((neck - hips) * headWithoutFace);
   if (const auto top = read(Joint::HeadTop))
   {
      headTop = *top;
   }
   else if (const auto nose = read(Joint::Nose))
   {
      headTop = *nose + ((*nose - neck) * headAboveNose);
   }

   RigProposal proposal;
   proposal.source = RigSource::PoseModel;
   const int hip = addProposedBone(proposal, "hip", -1, hips, hips + ((neck - hips) * hipBoneShare), false);
   addLimb(
      proposal,
      read,
      {Joint::LeftHip, Joint::LeftKnee, Joint::LeftAnkle, Joint::LeftBigToe},
      hip,
      {"thigh_l", "shin_l", "foot_l"},
      footShare,
      true
   );
   addLimb(
      proposal,
      read,
      {Joint::RightHip, Joint::RightKnee, Joint::RightAnkle, Joint::RightBigToe},
      hip,
      {"thigh_r", "shin_r", "foot_r"},
      footShare,
      true
   );
   const int torso = addProposedBone(proposal, "torso", hip, hips, neck);
   addLimb(
      proposal,
      read,
      {Joint::LeftShoulder, Joint::LeftElbow, Joint::LeftWrist, Joint::Count},
      torso,
      {"upper_arm_l", "forearm_l", "hand_l"},
      handShare,
      false
   );
   addLimb(
      proposal,
      read,
      {Joint::RightShoulder, Joint::RightElbow, Joint::RightWrist, Joint::Count},
      torso,
      {"upper_arm_r", "forearm_r", "hand_r"},
      handShare,
      false
   );
   // Last, so it draws on top: raised arms pass behind the face, not over it.
   addProposedBone(proposal, "head", torso, neck, headTop);
   return proposal;
}

RigProposal proposeFromLayers(const std::vector<DrawnLayer>& layers)
{
   RigProposal proposal;
   proposal.source = RigSource::LayerNames;
   if (layers.empty())
   {
      return proposal;
   }

   // What each layer is; the largest of several torsos is the torso, the others are just parts.
   std::vector<NamedLayer> named;
   for (const DrawnLayer& layer : layers)
   {
      const std::vector<std::string> words = wordsOf(layer.name);
      named.push_back({&layer, kindOf(words), sideOf(words)});
   }
   auto area = [](const NamedLayer& n) { return n.layer->image.width * n.layer->image.height; };
   auto findKind = [&](PartKind kind, Side side = Side::None) -> NamedLayer*
   {
      NamedLayer* best = nullptr;
      for (NamedLayer& n : named)
      {
         if ((n.kind == kind) && (n.side == side) && ((best == nullptr) || (area(n) > area(*best))))
         {
            best = &n;
         }
      }
      return best;
   };

   // Limbs without a side: the picture's left is the character's right (drawn facing us).
   double minX = std::numeric_limits<double>::max();
   double maxX = std::numeric_limits<double>::lowest();
   for (const DrawnLayer& layer : layers)
   {
      minX = std::min(minX, static_cast<double>(layer.left));
      maxX = std::max(maxX, static_cast<double>(layer.left + layer.image.width));
   }
   const NamedLayer* torsoLayer = findKind(PartKind::Torso);
   const double middleX = (torsoLayer != nullptr) ? centreOf(*torsoLayer->layer).x : (minX + maxX) / 2.0;
   for (NamedLayer& n : named)
   {
      const bool isLimb = (n.kind != PartKind::Other) && (n.kind != PartKind::Torso) && (n.kind != PartKind::Head);
      if (isLimb && (n.side == Side::None))
      {
         n.side = (centreOf(*n.layer).x < middleX) ? Side::Right : Side::Left;
      }
   }

   std::map<const DrawnLayer*, int> boneOfLayer;
   auto carry = [&](const NamedLayer& n, int bone)
   {
      boneOfLayer[n.layer] = bone;
      proposal.parts.push_back({n.layer->name, bone});
   };

   int torso = -1;
   int hip = -1;
   Vec2 shoulderLine;
   Vec2 hipLine;
   double torsoHalfWidth = 0;
   if (torsoLayer != nullptr)
   {
      const DrawnLayer& t = *torsoLayer->layer;
      const Vec2 bottom{centreOf(t).x, static_cast<double>(t.top + t.image.height)};
      const Vec2 top{centreOf(t).x, static_cast<double>(t.top)};
      hip = addProposedBone(proposal, "hip", -1, bottom, bottom + ((top - bottom) * hipBoneShare), false);
      torso = addProposedBone(proposal, "torso", hip, bottom, top, false);
      carry(*torsoLayer, torso);
      shoulderLine = top + Vec2{0, t.image.height * 0.1};
      hipLine = bottom;
      torsoHalfWidth = t.image.width / 2.0;
   }
   else
   {
      shoulderLine = {middleX, 0};
      hipLine = {middleX, 0};
   }
   if (NamedLayer* head = findKind(PartKind::Head))
   {
      const DrawnLayer& h = *head->layer;
      const Vec2 bottom{centreOf(h).x, static_cast<double>(h.top + h.image.height)};
      carry(*head, addProposedBone(proposal, "head", torso, bottom, {bottom.x, static_cast<double>(h.top)}, false));
   }

   struct Chain
   {
      PartKind kinds[3];
      const char* names[3];
      bool isArm;
   };
   const Chain chains[] = {
      {{PartKind::UpperArm, PartKind::Forearm, PartKind::Hand}, {"upper_arm", "forearm", "hand"}, true},
      {{PartKind::Thigh, PartKind::Shin, PartKind::Foot}, {"thigh", "shin", "foot"}, false},
   };
   for (const Chain& chain : chains)
   {
      for (const Side side : {Side::Left, Side::Right})
      {
         // The picture's right holds the character's left.
         const double sideSign = (side == Side::Left) ? 1.0 : -1.0;
         const Vec2 line = chain.isArm ? shoulderLine : hipLine;
         Vec2 joint = line + Vec2{sideSign * torsoHalfWidth * (chain.isArm ? 1.0 : 0.5), 0};
         int parent = chain.isArm ? torso : hip;
         for (int i = 0; i < 3; ++i)
         {
            NamedLayer* part = findKind(chain.kinds[i], side);
            if (part == nullptr)
            {
               continue;
            }
            const auto [pivot, tip] = limbFrom(*part->layer, joint);
            const int bone = addProposedBone(proposal, chain.names[i] + sideSuffix(side), parent, pivot, tip, false);
            proposal.bones[bone].isLimbEnd = (i == 2);
            carry(*part, bone);
            parent = bone;
            joint = tip;
         }
      }
   }

   if (proposal.bones.empty())
   {
      proposal.note = "No layer names Kinetik knows (head, torso, arm, forearm, hand, leg, shin, foot): the parts keep their own bones";
      return proposal;
   }

   // Every other layer hangs on the smallest named part it lies on, or else the nearest bone.
   for (const NamedLayer& n : named)
   {
      if (boneOfLayer.contains(n.layer))
      {
         continue;
      }
      const Vec2 c = centreOf(*n.layer);
      int bone = -1;
      int smallest = std::numeric_limits<int>::max();
      for (const auto& [layer, b] : boneOfLayer)
      {
         const int size = layer->image.width * layer->image.height;
         if (contains(*layer, c) && (size < smallest))
         {
            bone = b;
            smallest = size;
         }
      }
      if (bone < 0)
      {
         double nearest = std::numeric_limits<double>::max();
         for (size_t b = 0; b < proposal.bones.size(); ++b)
         {
            const double d = distanceToSegment(c, proposal.bones[b].start, proposal.bones[b].end);
            if (d < nearest)
            {
               nearest = d;
               bone = static_cast<int>(b);
            }
         }
      }
      proposal.parts.push_back({n.layer->name, bone});
   }

   // Back to front as in the drawing.
   std::map<std::string, size_t> order;
   for (size_t i = 0; i < layers.size(); ++i)
   {
      order.emplace(layers[i].name, i);
   }
   std::ranges::stable_sort(proposal.parts, {}, [&](const PartOnBone& p) { return order[p.part]; });
   return proposal;
}

RigProposal proposeFromShape(const Image& picture)
{
   RigProposal proposal;
   proposal.source = RigSource::Shape;
   const OpaqueBox box = opaqueBoxOf(picture);
   if (box.isEmpty())
   {
      proposal.note = "The picture has nothing drawn on it";
      return proposal;
   }
   // Upright shapes grow from the bottom, where they stand; lying ones from the left.
   const bool isUpright = (box.bottom - box.top) >= (box.right - box.left);
   const double from = isUpright ? box.bottom : box.left;
   const double to = isUpright ? box.top : box.right;
   Vec2 previous = middleAcross(picture, box, isUpright, from);
   int parent = -1;
   for (int i = 1; i <= shapeBones; ++i)
   {
      const Vec2 next = middleAcross(picture, box, isUpright, from + ((to - from) * i / shapeBones));
      parent = addProposedBone(proposal, "body_" + std::to_string(i), parent, previous, next);
      previous = next;
   }
   return proposal;
}

RigProposal proposeForPicture(const Image& picture, PoseDetector* detector, const std::string& missingDetector)
{
   const std::optional<FigureOutline> outline = readFigureOutline(picture);
   if (detector != nullptr)
   {
      BodyFrame joints = detector->detect(onWhite(picture));
      if (outline)
      {
         takeArmsFromOutline(joints, *outline);
      }
      if (auto person = proposeFromJoints(joints))
      {
         return *person;
      }
   }
   if (outline)
   {
      if (auto figure = proposeFromJoints(outline->joints))
      {
         figure->source = RigSource::Outline;
         figure->note = (detector != nullptr) ? "The pose model found no person, so the bones follow the figure's outline"
                                              : "The bones follow the figure's outline: " + missingDetector;
         return *figure;
      }
   }
   RigProposal shape = proposeFromShape(picture);
   if (shape.note.empty())
   {
      shape.note = (detector != nullptr) ? "No person found in the picture, so the bones follow its shape"
                                         : "The bones follow the picture's shape: " + missingDetector;
   }
   return shape;
}

LayeredImage cutIntoParts(const Image& picture, const RigProposal& proposal)
{
   LayeredImage cut;
   cut.width = picture.width;
   cut.height = picture.height;
   const std::vector<int> bones = partBonesOf(proposal);
   const size_t count = std::min(bones.size(), maximumCutParts);
   if (count == 0)
   {
      return cut;
   }
   const double overlap = std::max(2.0, overlapShare * std::max(picture.width, picture.height));

   const std::vector<int> cutBones(bones.begin(), bones.begin() + static_cast<std::ptrdiff_t>(count));
   auto distanceTo = [&](size_t part, Vec2 p)
   {
      const ProposedBone& bone = proposal.bones[cutBones[part]];
      return distanceToSegment(p, bone.start, bone.end);
   };

   // Each drawn pixel belongs to the part whose bone is nearest, unless its patch belongs elsewhere.
   std::vector<int> owner(picture.pixels.size(), -1);
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         if (picture.at(x, y).a == 0)
         {
            continue;
         }
         const Vec2 p{x + 0.5, y + 0.5};
         size_t nearest = 0;
         double nearestDistance = distanceTo(0, p);
         for (size_t i = 1; i < count; ++i)
         {
            const double distance = distanceTo(i, p);
            if (distance < nearestDistance)
            {
               nearest = i;
               nearestDistance = distance;
            }
         }
         owner[static_cast<size_t>(y) * picture.width + x] = static_cast<int>(nearest);
      }
   }
   const Patches patches = colourPatches(picture);
   const std::set<int> hair = keepHairOnHead(picture, proposal, cutBones, patches, owner);
   keepPatchesOnTheirBones(picture, proposal, cutBones, patches, hair, owner);
   keepHemOnHips(picture, proposal, cutBones, patches, owner);

   std::vector<uint64_t> membership(picture.pixels.size(), 0);
   std::vector<double> distances(count);
   for (int y = 0; y < picture.height; ++y)
   {
      for (int x = 0; x < picture.width; ++x)
      {
         const int own = owner[static_cast<size_t>(y) * picture.width + x];
         if (own < 0)
         {
            continue;
         }
         const Vec2 p{x + 0.5, y + 0.5};
         const auto part = static_cast<size_t>(own);
         for (size_t i = 0; i < count; ++i)
         {
            distances[i] = distanceTo(i, p);
         }
         uint64_t bits = uint64_t{1} << part;
         // Near a joint the part on the other side gets the pixel too.
         for (size_t i = 0; i < count; ++i)
         {
            if ((i == part) || (distances[i] > distances[part] + overlap))
            {
               continue;
            }
            const auto joint = jointBetween(proposal, cutBones[part], cutBones[i]);
            if (!joint)
            {
               continue;
            }
            const double shorter = std::min(
               lengthOf(proposal.bones[cutBones[part]].end - proposal.bones[cutBones[part]].start),
               lengthOf(proposal.bones[cutBones[i]].end - proposal.bones[cutBones[i]].start)
            );
            if (lengthOf(p - *joint) <= std::max(overlap * 3, shorter * jointReachShare))
            {
               bits |= uint64_t{1} << i;
            }
         }
         membership[static_cast<size_t>(y) * picture.width + x] = bits;
      }
   }

   for (size_t i = 0; i < count; ++i)
   {
      const uint64_t bit = uint64_t{1} << i;
      OpaqueBox box{picture.width, picture.height, -1, -1};
      for (int y = 0; y < picture.height; ++y)
      {
         for (int x = 0; x < picture.width; ++x)
         {
            if ((membership[static_cast<size_t>(y) * picture.width + x] & bit) != 0)
            {
               box.left = std::min(box.left, x);
               box.top = std::min(box.top, y);
               box.right = std::max(box.right, x);
               box.bottom = std::max(box.bottom, y);
            }
         }
      }
      if (box.isEmpty())
      {
         continue;
      }
      DrawnLayer layer{proposal.parts[i].part, Image(box.right - box.left + 1, box.bottom - box.top + 1), box.left, box.top};
      for (int y = box.top; y <= box.bottom; ++y)
      {
         for (int x = box.left; x <= box.right; ++x)
         {
            if ((membership[static_cast<size_t>(y) * picture.width + x] & bit) != 0)
            {
               layer.image.at(x - box.left, y - box.top) = picture.at(x, y);
            }
         }
      }
      cut.layers.push_back(std::move(layer));
   }
   return cut;
}

RigProposal withWholePicture(RigProposal proposal, const std::string& part, const Image& picture)
{
   const OpaqueBox box = opaqueBoxOf(picture);
   const Vec2 centre = box.isEmpty() ? Vec2{picture.width / 2.0, picture.height / 2.0}
                                     : Vec2{(box.left + box.right + 1) / 2.0, (box.top + box.bottom + 1) / 2.0};
   int bone = -1;
   double nearest = std::numeric_limits<double>::max();
   for (const int candidate : partBonesOf(proposal))
   {
      const double d = distanceToSegment(centre, proposal.bones[candidate].start, proposal.bones[candidate].end);
      if (d < nearest)
      {
         nearest = d;
         bone = candidate;
      }
   }
   proposal.parts = {{part, bone}};
   return proposal;
}

std::vector<DrawnLayer> partsOnCanvas(const Project& project)
{
   std::vector<DrawnLayer> layers;
   const auto& boxes = project.settings.layerSource.parts;
   std::set<std::string> seen;
   for (const SlotData& slot : project.spine.rig.slots)
   {
      for (const RegionAttachment& attachment : slot.attachments)
      {
         const std::string name = attachment.imageName();
         const auto box = boxes.find(name);
         const Image* image = project.image(name);
         if ((box != boxes.end()) && (image != nullptr) && seen.insert(name).second)
         {
            layers.push_back({name, *image, box->second.left, box->second.top});
         }
      }
   }
   return layers;
}

void applyProposal(Project& project, const RigProposal& proposal)
{
   Rig& rig = project.spine.rig;
   if (proposal.bones.empty())
   {
      return;
   }
   ensureRootBone(project);
   const Vec2 rootOnCanvas = project.settings.layerSource.rootOnCanvas;
   auto toRig = [&](Vec2 canvas) { return Vec2{canvas.x - rootOnCanvas.x, rootOnCanvas.y - canvas.y}; };
   auto isTaken = [&rig](const std::string& name) { return rig.findBone(name) >= 0; };

   // The bones are added under names of their own first: the parts' bones may carry the names.
   std::vector<std::string> names(proposal.bones.size());
   for (size_t i = 0; i < proposal.bones.size(); ++i)
   {
      const ProposedBone& wanted = proposal.bones[i];
      const int parent = (wanted.parent < 0) ? rootBone(rig) : rig.findBone(names[wanted.parent]);
      const int bone = addBone(project, parent, toRig(wanted.start), toRig(wanted.end));
      names[i] = uniqueName(wanted.name, isTaken);
      renameBone(rig, bone, names[i]);
   }

   std::set<std::string> formerBones;
   const std::set<std::string> newBones(names.begin(), names.end());
   for (const PartOnBone& part : proposal.parts)
   {
      const int slot = slotShowing(rig, part.part);
      if ((slot < 0) || (part.bone < 0))
      {
         continue;
      }
      const std::string& former = rig.bones[rig.slots[slot].bone].name;
      if ((rig.slots[slot].bone != rootBone(rig)) && !newBones.contains(former))
      {
         formerBones.insert(former);
      }
      setSlotBone(rig, slot, rig.findBone(names[part.bone]));
   }
   for (const std::string& former : formerBones)
   {
      const int bone = rig.findBone(former);
      const bool isUsed = std::ranges::any_of(rig.slots, [bone](const SlotData& s) { return s.bone == bone; });
      if ((bone >= 0) && !isUsed)
      {
         deleteBone(project, bone);
      }
   }

   for (size_t i = 0; i < proposal.bones.size(); ++i)
   {
      const ProposedBone& wanted = proposal.bones[i];
      if ((names[i] != wanted.name) && !isTaken(wanted.name))
      {
         renameBone(rig, rig.findBone(names[i]), wanted.name);
         names[i] = wanted.name;
      }
   }
   for (size_t i = 0; i < proposal.bones.size(); ++i)
   {
      const int bone = rig.findBone(names[i]);
      if (proposal.bones[i].isLimbEnd && canBeLimbEnd(rig, bone) && (limbEndConstraint(rig, bone) < 0))
      {
         markLimbEnd(project, bone);
      }
   }
   fitIkTargetsToChains(rig);
}

void importAndRig(Project& project, const LayeredImage& drawing, const RigProposal& proposal, const std::string& sourceFile)
{
   importLayers(project, drawing, sourceFile);
   applyProposal(project, proposal);
}
