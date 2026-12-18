#include "motion/auto_rig.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>

#include "core/layer_import.h"
#include "core/rig_building.h"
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
constexpr size_t maximumCutParts = 64;  // one bit each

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
   addProposedBone(proposal, "head", torso, neck, headTop);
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
   if (detector != nullptr)
   {
      if (auto person = proposeFromJoints(detector->detect(onWhite(picture))))
      {
         return *person;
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

   std::vector<uint64_t> membership(picture.pixels.size(), 0);
   std::vector<double> distances(count);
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
         for (size_t i = 0; i < count; ++i)
         {
            const ProposedBone& bone = proposal.bones[bones[i]];
            distances[i] = distanceToSegment(p, bone.start, bone.end);
            if (distances[i] < distances[nearest])
            {
               nearest = i;
            }
         }
         uint64_t bits = uint64_t{1} << nearest;
         // Near a joint the part on the other side gets the pixel too.
         for (size_t i = 0; i < count; ++i)
         {
            if ((i == nearest) || (distances[i] > distances[nearest] + overlap))
            {
               continue;
            }
            const auto joint = jointBetween(proposal, bones[nearest], bones[i]);
            if (!joint)
            {
               continue;
            }
            const double shorter = std::min(
               lengthOf(proposal.bones[bones[nearest]].end - proposal.bones[bones[nearest]].start),
               lengthOf(proposal.bones[bones[i]].end - proposal.bones[bones[i]].start)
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
