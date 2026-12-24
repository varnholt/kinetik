#include "motion/figure_outline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace
{
constexpr uint8_t solidAlpha = 128;     // fainter pixels are the soft edge, not the figure
constexpr double fringeShare = 0.01;    // of the figure's width: narrower runs of pixels are fringe
constexpr double feetShare = 0.15;      // of the figure's height: where the two feet are looked for
constexpr double shortestLegs = 0.15;   // of the figure's height
constexpr double torsoRowShare = 0.15;  // of the way from the legs up to the top: where the body is measured
constexpr double widestTorso = 1.6;     // times the width of the legs where they meet
constexpr double neckSearchFrom = 0.1;  // of the way from the top of the head to the legs
constexpr double neckSearchTo = 0.7;
constexpr double neckWithoutNarrowing = 0.3;            // of that way, when nothing narrows below the head
constexpr double narrowNeck = 0.95;                     // of the head's width: narrower rows can be the neck
constexpr double shoulderBelowNeck = 0.12;              // of the way from the neck to the legs
constexpr double shoulderInset = 0.1;                   // of the body's width
constexpr double kneeShare = 0.5;                       // of the legs, from where they meet down
constexpr double ankleAboveGround = 0.1;                // of the legs
constexpr double handShare = 0.35;                      // of the forearm, as the auto-rig's hands
constexpr double elbowShare = 1.0 / (2.0 + handShare);  // of the way from the shoulder to the fingertips
constexpr double wristShare = 2.0 / (2.0 + handShare);
constexpr double bandShare = 0.05;     // of the arm: how wide the ring is the elbow and wrist are found in
constexpr double smallestArm = 0.005;  // of the figure's pixels
constexpr double armReach = 0.5;       // of the body's length: how far from the shoulder an arm starts
constexpr double offArmShare = 0.2;    // of the arm's length: how far a joint may lie off the drawn arm
constexpr double outlineConfidence = 0.9;

struct Run
{
   int from = 0;
   int to = 0;  // inclusive

   double middle() const
   {
      return (from + to) / 2.0;
   }

   bool holds(double x) const
   {
      return (x >= from) && (x <= to + 1);
   }

   bool overlaps(const Run& other) const
   {
      return (from <= other.to) && (to >= other.from);
   }
};

class Silhouette
{
public:
   explicit Silhouette(const Image& picture) : _width(picture.width), _height(picture.height), _solid(picture.pixels.size())
   {
      for (size_t i = 0; i < picture.pixels.size(); ++i)
      {
         _solid[i] = (picture.pixels[i].a >= solidAlpha) ? 1 : 0;
      }
   }

   int width() const
   {
      return _width;
   }

   int height() const
   {
      return _height;
   }

   bool isSolid(int x, int y) const
   {
      return (x >= 0) && (y >= 0) && (x < _width) && (y < _height) && (_solid[static_cast<size_t>(y) * _width + x] != 0);
   }

   // The runs of solid pixels in row `y`, without those shorter than `shortest`.
   std::vector<Run> runs(int y, int shortest) const
   {
      std::vector<Run> found;
      int x = 0;
      while (x < _width)
      {
         if (!isSolid(x, y))
         {
            ++x;
            continue;
         }
         const int from = x;
         while (isSolid(x, y))
         {
            ++x;
         }
         if (x - from >= shortest)
         {
            found.push_back({from, x - 1});
         }
      }
      return found;
   }

private:
   int _width = 0;
   int _height = 0;
   std::vector<uint8_t> _solid;
};

struct Box
{
   int left = std::numeric_limits<int>::max();
   int top = std::numeric_limits<int>::max();
   int right = -1;
   int bottom = -1;
   int pixels = 0;
};

Box solidBox(const Silhouette& silhouette)
{
   Box box;
   for (int y = 0; y < silhouette.height(); ++y)
   {
      for (int x = 0; x < silhouette.width(); ++x)
      {
         if (silhouette.isSolid(x, y))
         {
            box.left = std::min(box.left, x);
            box.top = std::min(box.top, y);
            box.right = std::max(box.right, x);
            box.bottom = std::max(box.bottom, y);
            ++box.pixels;
         }
      }
   }
   return box;
}

std::optional<Run> runHolding(const std::vector<Run>& runs, double x)
{
   for (const Run& run : runs)
   {
      if (run.holds(x))
      {
         return run;
      }
   }
   return std::nullopt;
}

// The two legs, followed up from the feet to where they meet. Index 0 is the picture's left.
struct Legs
{
   int crotch = 0;                        // the highest row where the legs are still apart
   int bottom = 0;                        // the lowest drawn row
   std::vector<std::array<Run, 2>> rows;  // from the crotch down to where the feet were found

   std::array<Run, 2> at(int y) const
   {
      const int index = std::clamp(y - crotch, 0, static_cast<int>(rows.size()) - 1);
      return rows[index];
   }

   double middleOf(int leg, int y) const
   {
      return at(y)[leg].middle();
   }
};

std::optional<Legs> findLegs(const Silhouette& silhouette, const Box& box, int shortest)
{
   const int figureHeight = box.bottom - box.top + 1;
   int start = -1;
   std::vector<Run> runs;
   for (int y = box.bottom; y >= box.bottom - (figureHeight * feetShare); --y)
   {
      runs = silhouette.runs(y, shortest);
      if (runs.size() >= 2)
      {
         start = y;
         break;
      }
   }
   if (start < 0)
   {
      return std::nullopt;
   }

   std::array<Run, 2> legs{runs.front(), runs.back()};
   std::vector<std::array<Run, 2>> rows{legs};
   for (int y = start - 1; y >= box.top; --y)
   {
      runs = silhouette.runs(y, shortest);
      std::optional<Run> left;
      std::optional<Run> right;
      for (const Run& run : runs)
      {
         if (!left && run.overlaps(legs[0]))
         {
            left = run;
         }
         if (run.overlaps(legs[1]))
         {
            right = run;
         }
      }
      if (!left || !right || (left->from == right->from))
      {
         break;
      }
      legs = {*left, *right};
      rows.push_back(legs);
   }
   std::ranges::reverse(rows);
   Legs found{.crotch = start - static_cast<int>(rows.size()) + 1, .bottom = box.bottom, .rows = std::move(rows)};
   if ((found.bottom - found.crotch) < (figureHeight * shortestLegs))
   {
      return std::nullopt;
   }
   return found;
}

// Where the head narrows into the body: the narrowest row of the middle column below the head's
// widest row.
int findNeck(const Silhouette& silhouette, int top, int crotch, double middleX, int shortest)
{
   const int span = crotch - top;
   int neck = -1;
   int narrowest = std::numeric_limits<int>::max();
   int stretchEnd = -1;
   int widestAbove = 0;
   int widest = 0;
   for (int y = top + static_cast<int>(span * neckSearchFrom); y <= top + static_cast<int>(span * neckSearchTo); ++y)
   {
      const auto run = runHolding(silhouette.runs(y, shortest), middleX);
      const int width = run ? (run->to - run->from + 1) : 0;
      if (width < narrowest)
      {
         narrowest = width;
         neck = y;
         stretchEnd = y;
         widestAbove = widest;
      }
      else if ((width == narrowest) && (stretchEnd == y - 1))
      {
         stretchEnd = y;
      }
      widest = std::max(widest, width);
   }
   if ((neck < 0) || (narrowest >= widestAbove * narrowNeck))
   {
      return top + static_cast<int>(span * neckWithoutNarrowing);
   }
   return (neck + stretchEnd) / 2;
}

// The pixel group of one arm: drawn pixels apart from the body, the legs and the head.
struct Piece
{
   std::vector<Vec2> pixels;
   double nearest = std::numeric_limits<double>::max();  // to the shoulder
};

void put(BodyFrame& frame, Joint joint, Vec2 position)
{
   frame[joint] = {position, outlineConfidence};
}

// The middle of the arm's pixels at `distance` from the shoulder.
Vec2 alongArm(const std::vector<Vec2>& arm, Vec2 shoulder, Vec2 fingertips, double share)
{
   const double length = lengthOf(fingertips - shoulder);
   const double distance = length * share;
   const double band = std::max(1.0, length * bandShare);
   Vec2 sum;
   int count = 0;
   for (const Vec2& p : arm)
   {
      if (std::abs(lengthOf(p - shoulder) - distance) <= band)
      {
         sum = sum + p;
         ++count;
      }
   }
   return (count > 0) ? sum * (1.0 / count) : shoulder + ((fingertips - shoulder) * share);
}

double distanceToPixels(const std::vector<Vec2>& pixels, Vec2 point)
{
   double nearest = std::numeric_limits<double>::max();
   for (const Vec2& p : pixels)
   {
      nearest = std::min(nearest, lengthOf(p - point));
   }
   return nearest;
}

struct ArmJoints
{
   Joint shoulder;
   Joint elbow;
   Joint wrist;
};
}  // namespace

std::optional<FigureOutline> readFigureOutline(const Image& picture)
{
   const Silhouette silhouette(picture);
   const Box box = solidBox(silhouette);
   if (box.pixels == 0)
   {
      return std::nullopt;
   }
   const int shortest = std::max(1, static_cast<int>(std::lround((box.right - box.left + 1) * fringeShare)));
   const auto legs = findLegs(silhouette, box, shortest);
   if (!legs)
   {
      return std::nullopt;
   }
   const int crotch = legs->crotch;
   const std::array<Run, 2> legsAtCrotch = legs->at(crotch);
   const double middleX = (legsAtCrotch[0].middle() + legsAtCrotch[1].middle()) / 2.0;

   // The body: the run over the middle a little above the legs, no wider than the legs allow.
   std::optional<Run> torso;
   for (int y = crotch - static_cast<int>((crotch - box.top) * torsoRowShare); y < crotch; ++y)
   {
      torso = runHolding(silhouette.runs(y, shortest), middleX);
      if (torso)
      {
         break;
      }
   }
   if (!torso)
   {
      return std::nullopt;
   }
   const double legsHalfWidth = (legsAtCrotch[1].to - legsAtCrotch[0].from + 1) / 2.0;
   const double torsoLeft = std::max<double>(torso->from, middleX - (legsHalfWidth * widestTorso));
   const double torsoRight = std::min<double>(torso->to, middleX + (legsHalfWidth * widestTorso));
   const double torsoWidth = torsoRight - torsoLeft + 1;

   const int neck = findNeck(silhouette, box.top, crotch, middleX, shortest);
   double headLeft = middleX;
   double headRight = middleX;
   for (int y = box.top; y < neck; ++y)
   {
      if (const auto run = runHolding(silhouette.runs(y, shortest), middleX))
      {
         headLeft = std::min<double>(headLeft, run->from);
         headRight = std::max<double>(headRight, run->to);
      }
   }
   const auto topRun = runHolding(silhouette.runs(box.top, 1), middleX);

   FigureOutline outline;
   BodyFrame& joints = outline.joints;
   put(joints, Joint::HeadTop, {topRun ? topRun->middle() : middleX, static_cast<double>(box.top)});
   put(joints, Joint::Neck, {middleX, static_cast<double>(neck)});
   put(joints, Joint::HipCentre, {middleX, static_cast<double>(crotch)});
   // Facing us: the picture's right holds the character's left.
   const double legLength = legs->bottom - crotch;
   const int knee = crotch + static_cast<int>(legLength * kneeShare);
   const int ankle = legs->bottom - static_cast<int>(legLength * ankleAboveGround);
   put(joints, Joint::LeftHip, {legs->middleOf(1, crotch), static_cast<double>(crotch)});
   put(joints, Joint::RightHip, {legs->middleOf(0, crotch), static_cast<double>(crotch)});
   put(joints, Joint::LeftKnee, {legs->middleOf(1, knee), static_cast<double>(knee)});
   put(joints, Joint::RightKnee, {legs->middleOf(0, knee), static_cast<double>(knee)});
   put(joints, Joint::LeftAnkle, {legs->middleOf(1, ankle), static_cast<double>(ankle)});
   put(joints, Joint::RightAnkle, {legs->middleOf(0, ankle), static_cast<double>(ankle)});

   const double shoulderY = neck + ((crotch - neck) * shoulderBelowNeck);
   const Vec2 rightShoulder{torsoLeft + (torsoWidth * shoulderInset), shoulderY};
   const Vec2 leftShoulder{torsoRight - (torsoWidth * shoulderInset), shoulderY};

   // The arms: what is drawn beside the body, the legs and the head, near a shoulder.
   auto isBody = [&](int x, int y)
   {
      if (y <= crotch)
      {
         const bool isTorso = (x >= torsoLeft) && (x <= torsoRight);
         const bool isHead = (y < neck) && (x >= headLeft) && (x <= headRight);
         return isTorso || isHead;
      }
      const std::array<Run, 2> legRuns = legs->at(y);
      return legRuns[0].holds(x) || legRuns[1].holds(x);
   };
   std::vector<uint8_t> visited(picture.pixels.size(), 0);
   const double armDistance = (crotch - neck) * armReach;
   std::array<Piece, 2> arms;  // the picture's left (the character's right), the picture's right
   for (int y = box.top; y <= box.bottom; ++y)
   {
      for (int x = box.left; x <= box.right; ++x)
      {
         const size_t index = static_cast<size_t>(y) * picture.width + x;
         if ((visited[index] != 0) || !silhouette.isSolid(x, y) || isBody(x, y))
         {
            continue;
         }
         Piece piece;
         std::vector<std::pair<int, int>> open{{x, y}};
         visited[index] = 1;
         Vec2 sum;
         while (!open.empty())
         {
            const auto [px, py] = open.back();
            open.pop_back();
            piece.pixels.push_back({px + 0.5, py + 0.5});
            sum = sum + Vec2{px + 0.5, py + 0.5};
            for (int dy = -1; dy <= 1; ++dy)
            {
               for (int dx = -1; dx <= 1; ++dx)
               {
                  const int nx = px + dx;
                  const int ny = py + dy;
                  if (!silhouette.isSolid(nx, ny) || isBody(nx, ny))
                  {
                     continue;
                  }
                  const size_t next = static_cast<size_t>(ny) * picture.width + nx;
                  if (visited[next] == 0)
                  {
                     visited[next] = 1;
                     open.push_back({nx, ny});
                  }
               }
            }
         }
         if (piece.pixels.size() < box.pixels * smallestArm)
         {
            continue;
         }
         const int side = ((sum.x / piece.pixels.size()) < middleX) ? 0 : 1;
         piece.nearest = distanceToPixels(piece.pixels, (side == 0) ? rightShoulder : leftShoulder);
         if ((piece.nearest <= armDistance) && (piece.pixels.size() > arms[side].pixels.size()))
         {
            arms[side] = std::move(piece);
         }
      }
   }

   // An arm that stands out turns where it meets the body; otherwise the shoulder is a guess.
   auto placeArm = [&](const std::vector<Vec2>& arm, Vec2 shoulder, const ArmJoints& names)
   {
      put(joints, names.shoulder, shoulder);
      if (arm.empty())
      {
         return;
      }
      const Vec2 edge{(shoulder.x < middleX) ? torsoLeft : torsoRight, shoulder.y};
      shoulder = *std::ranges::min_element(arm, {}, [&](Vec2 p) { return lengthOf(p - edge); });
      put(joints, names.shoulder, shoulder);
      Vec2 fingertips = shoulder;
      for (const Vec2& p : arm)
      {
         if (lengthOf(p - shoulder) > lengthOf(fingertips - shoulder))
         {
            fingertips = p;
         }
      }
      put(joints, names.elbow, alongArm(arm, shoulder, fingertips, elbowShare));
      put(joints, names.wrist, alongArm(arm, shoulder, fingertips, wristShare));
   };
   outline.rightArm = std::move(arms[0].pixels);
   outline.leftArm = std::move(arms[1].pixels);
   placeArm(outline.rightArm, rightShoulder, {Joint::RightShoulder, Joint::RightElbow, Joint::RightWrist});
   placeArm(outline.leftArm, leftShoulder, {Joint::LeftShoulder, Joint::LeftElbow, Joint::LeftWrist});
   return outline;
}

void takeArmsFromOutline(BodyFrame& joints, const FigureOutline& outline)
{
   // The outline takes the figure as facing us; the pose model may see it from the back.
   const JointSample& leftHip = joints[Joint::LeftHip];
   const JointSample& rightHip = joints[Joint::RightHip];
   const bool isFromBehind = isSeen(leftHip) && isSeen(rightHip) && (leftHip.position.x < rightHip.position.x);
   const std::vector<Vec2>& leftArm = isFromBehind ? outline.rightArm : outline.leftArm;
   const std::vector<Vec2>& rightArm = isFromBehind ? outline.leftArm : outline.rightArm;
   const ArmJoints outlineLeft{Joint::LeftShoulder, Joint::LeftElbow, Joint::LeftWrist};
   const ArmJoints outlineRight{Joint::RightShoulder, Joint::RightElbow, Joint::RightWrist};

   auto check = [&](const std::vector<Vec2>& arm, const ArmJoints& names, const ArmJoints& outlineNames)
   {
      if (arm.empty())
      {
         return;
      }
      const JointSample& shoulder = outline.joints[outlineNames.shoulder];
      const JointSample& wrist = outline.joints[outlineNames.wrist];
      const double allowed = std::max(2.0, lengthOf(wrist.position - shoulder.position) * offArmShare);
      auto isOnArm = [&](Joint joint)
      {
         const JointSample& sample = joints[joint];
         return isSeen(sample) && (distanceToPixels(arm, sample.position) <= allowed);
      };
      if (isOnArm(names.elbow) && isOnArm(names.wrist))
      {
         return;
      }
      joints[names.shoulder] = shoulder;
      joints[names.elbow] = outline.joints[outlineNames.elbow];
      joints[names.wrist] = wrist;
   };
   check(leftArm, outlineLeft, isFromBehind ? outlineRight : outlineLeft);
   check(rightArm, outlineRight, isFromBehind ? outlineLeft : outlineRight);
}
