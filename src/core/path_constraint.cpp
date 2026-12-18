#include "core/path_constraint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

// A port of PathConstraint.update and computeWorldPositions of the Spine runtimes (4.1). The
// numbers below are the runtime's: its epsilon, and the step sizes of its forward differencing
// (four steps to measure a whole curve, ten to find a distance within one).
namespace
{
constexpr double epsilon = 0.00001;
constexpr double tangentEpsilon = 0.001;
constexpr int noCurve = -1;
constexpr int beforeCurve = -2;
constexpr int afterCurve = -3;
constexpr int floatsPerVertex = 2;
constexpr int floatsPerCurve = 6;      // a point and both handles, x and y each
constexpr int floatsPerPlacement = 3;  // x, y, rotation
constexpr int segmentCount = 10;
constexpr double segmentFraction = 0.1;
constexpr double measureCurveDdf = 0.1875;
constexpr double measureCurveDddf = 0.09375;
constexpr double measureCurveDf = 0.75;
constexpr double segmentDdf = 0.03;
constexpr double segmentDddf = 0.006;
constexpr double segmentDf = 0.3;
constexpr double oneSixth = 1.0 / 6.0;
constexpr double pi = std::numbers::pi;

using Floats = std::vector<double>;

void addBeforePosition(double p, const double* temp, double* out)
{
   const double x1 = temp[0];
   const double y1 = temp[1];
   const double r = std::atan2(temp[3] - y1, temp[2] - x1);
   out[0] = x1 + p * std::cos(r);
   out[1] = y1 + p * std::sin(r);
   out[2] = r;
}

void addAfterPosition(double p, const double* temp, double* out)
{
   const double x1 = temp[2];
   const double y1 = temp[3];
   const double r = std::atan2(y1 - temp[1], x1 - temp[0]);
   out[0] = x1 + p * std::cos(r);
   out[1] = y1 + p * std::sin(r);
   out[2] = r;
}

// The point at `p` (0..1) of the bezier in `c` (x1, y1, cx1, cy1, cx2, cy2, x2, y2), and its
// tangent when asked for.
void addCurvePosition(double p, const double* c, double* out, bool hasTangent)
{
   const double x1 = c[0], y1 = c[1], cx1 = c[2], cy1 = c[3], cx2 = c[4], cy2 = c[5], x2 = c[6], y2 = c[7];
   if ((p < epsilon) || std::isnan(p))
   {
      out[0] = x1;
      out[1] = y1;
      out[2] = std::atan2(cy1 - y1, cx1 - x1);
      return;
   }
   const double tt = p * p, ttt = tt * p, u = 1 - p, uu = u * u, uuu = uu * u;
   const double ut = u * p, ut3 = ut * 3, uut3 = u * ut3, utt3 = ut3 * p;
   const double x = x1 * uuu + cx1 * uut3 + cx2 * utt3 + x2 * ttt;
   const double y = y1 * uuu + cy1 * uut3 + cy2 * utt3 + y2 * ttt;
   out[0] = x;
   out[1] = y;
   if (hasTangent)
   {
      if (p < tangentEpsilon)
      {
         out[2] = std::atan2(cy1 - y1, cx1 - x1);
      }
      else
      {
         out[2] = std::atan2(y - (y1 * uu + cy1 * ut * 2 + cy2 * tt), x - (x1 * uu + cx1 * ut * 2 + cx2 * tt));
      }
   }
}

// How the spaces between bones turn into distances along a path of `pathLength`.
double spacingMultiplier(PathSpacingMode mode, double pathLength, int spacesCount)
{
   switch (mode)
   {
      case PathSpacingMode::Percent:
         return pathLength;
      case PathSpacingMode::Proportional:
         return pathLength / spacesCount;
      case PathSpacingMode::Length:
      case PathSpacingMode::Fixed:
         break;
   }
   return 1.0;
}

// The runtime's positions for paths that keep the lengths stored in the file.
Floats positionsByStoredLengths(
   const PathConstraintData& data,
   const PathAttachment& path,
   const Floats& vertices,
   double position,
   const Floats& spaces,
   bool tangents
)
{
   const int spacesCount = static_cast<int>(spaces.size());
   Floats out(spacesCount * floatsPerPlacement + 2);
   const bool closed = path.closed;
   const int verticesLength = static_cast<int>(vertices.size());
   const int curveCount = verticesLength / floatsPerCurve - (closed ? 1 : 2);
   if ((curveCount < 0) || (curveCount >= static_cast<int>(path.lengths.size())))
   {
      return out;
   }
   const Floats& lengths = path.lengths;
   const double pathLength = lengths[curveCount];
   if (data.positionMode == PathPositionMode::Percent)
   {
      position *= pathLength;
   }
   const double multiplier = spacingMultiplier(data.spacingMode, pathLength, spacesCount);
   std::array<double, 8> world{};
   auto copy = [&vertices, &world](int from, int count, int to) { std::copy_n(vertices.begin() + from, count, world.begin() + to); };
   int prevCurve = noCurve;
   for (int i = 0, o = 0, curve = 0; i < spacesCount; ++i, o += floatsPerPlacement)
   {
      const double space = spaces[i] * multiplier;
      position += space;
      double p = position;
      if (closed)
      {
         p = std::fmod(p, pathLength);
         if (p < 0)
         {
            p += pathLength;
         }
         curve = 0;
      }
      else if (p < 0)
      {
         if (prevCurve != beforeCurve)
         {
            prevCurve = beforeCurve;
            copy(2, 4, 0);
         }
         addBeforePosition(p, world.data(), &out[o]);
         continue;
      }
      else if (p > pathLength)
      {
         if (prevCurve != afterCurve)
         {
            prevCurve = afterCurve;
            copy(verticesLength - 6, 4, 0);
         }
         addAfterPosition(p - pathLength, world.data(), &out[o]);
         continue;
      }
      for (;; ++curve)
      {
         const double length = lengths[curve];
         if (p > length)
         {
            continue;
         }
         if (curve == 0)
         {
            p /= length;
         }
         else
         {
            const double prev = lengths[curve - 1];
            p = (p - prev) / (length - prev);
         }
         break;
      }
      if (curve != prevCurve)
      {
         prevCurve = curve;
         if (closed && (curve == curveCount))
         {
            copy(verticesLength - 4, 4, 0);
            copy(0, 4, 4);
         }
         else
         {
            copy(curve * floatsPerCurve + 2, 8, 0);
         }
      }
      addCurvePosition(p, world.data(), &out[o], tangents || ((i > 0) && (space < epsilon)));
   }
   return out;
}

// The runtime's positions for constant speed: curves are measured in the current pose, so bones
// are spread by real distance.
Floats positionsAtConstantSpeed(
   const PathConstraintData& data,
   const PathAttachment& path,
   const Floats& vertices,
   double position,
   const Floats& spaces,
   bool tangents
)
{
   const int spacesCount = static_cast<int>(spaces.size());
   Floats out(spacesCount * floatsPerPlacement + 2);
   const bool closed = path.closed;
   int verticesLength = static_cast<int>(vertices.size());
   int curveCount = verticesLength / floatsPerCurve;
   Floats world;
   if (closed)
   {
      verticesLength += 2;
      world.assign(vertices.begin() + 2, vertices.end());
      world.push_back(vertices[0]);
      world.push_back(vertices[1]);
      world.push_back(world[0]);
      world.push_back(world[1]);
   }
   else
   {
      --curveCount;
      verticesLength -= 4;
      world.assign(vertices.begin() + 2, vertices.begin() + 2 + verticesLength);
   }
   if (curveCount <= 0)
   {
      return out;
   }

   Floats curves(curveCount);
   double pathLength = 0;
   double x1 = world[0], y1 = world[1], cx1 = 0, cy1 = 0, cx2 = 0, cy2 = 0, x2 = 0, y2 = 0;
   double tmpx = 0, tmpy = 0, dddfx = 0, dddfy = 0, ddfx = 0, ddfy = 0, dfx = 0, dfy = 0;
   for (int i = 0, w = 2; i < curveCount; ++i, w += floatsPerCurve)
   {
      cx1 = world[w];
      cy1 = world[w + 1];
      cx2 = world[w + 2];
      cy2 = world[w + 3];
      x2 = world[w + 4];
      y2 = world[w + 5];
      tmpx = (x1 - cx1 * 2 + cx2) * measureCurveDdf;
      tmpy = (y1 - cy1 * 2 + cy2) * measureCurveDdf;
      dddfx = ((cx1 - cx2) * 3 - x1 + x2) * measureCurveDddf;
      dddfy = ((cy1 - cy2) * 3 - y1 + y2) * measureCurveDddf;
      ddfx = tmpx * 2 + dddfx;
      ddfy = tmpy * 2 + dddfy;
      dfx = (cx1 - x1) * measureCurveDf + tmpx + dddfx * oneSixth;
      dfy = (cy1 - y1) * measureCurveDf + tmpy + dddfy * oneSixth;
      pathLength += std::sqrt(dfx * dfx + dfy * dfy);
      dfx += ddfx;
      dfy += ddfy;
      ddfx += dddfx;
      ddfy += dddfy;
      pathLength += std::sqrt(dfx * dfx + dfy * dfy);
      dfx += ddfx;
      dfy += ddfy;
      pathLength += std::sqrt(dfx * dfx + dfy * dfy);
      dfx += ddfx + dddfx;
      dfy += ddfy + dddfy;
      pathLength += std::sqrt(dfx * dfx + dfy * dfy);
      curves[i] = pathLength;
      x1 = x2;
      y1 = y2;
   }

   if (data.positionMode == PathPositionMode::Percent)
   {
      position *= pathLength;
   }
   const double multiplier = spacingMultiplier(data.spacingMode, pathLength, spacesCount);

   std::array<double, segmentCount> segments{};
   std::array<double, 8> curvePoints{};
   double curveLength = 0;
   int prevCurve = noCurve;
   for (int i = 0, o = 0, curve = 0, segment = 0; i < spacesCount; ++i, o += floatsPerPlacement)
   {
      const double space = spaces[i] * multiplier;
      position += space;
      double p = position;
      if (closed)
      {
         p = std::fmod(p, pathLength);
         if (p < 0)
         {
            p += pathLength;
         }
         curve = 0;
      }
      else if (p < 0)
      {
         addBeforePosition(p, world.data(), &out[o]);
         continue;
      }
      else if (p > pathLength)
      {
         addAfterPosition(p - pathLength, &world[verticesLength - 4], &out[o]);
         continue;
      }

      for (;; ++curve)
      {
         const double length = curves[curve];
         if (p > length)
         {
            continue;
         }
         if (curve == 0)
         {
            p /= length;
         }
         else
         {
            const double prev = curves[curve - 1];
            p = (p - prev) / (length - prev);
         }
         break;
      }

      if (curve != prevCurve)
      {
         prevCurve = curve;
         const int ii = curve * floatsPerCurve;
         std::copy_n(world.begin() + ii, curvePoints.size(), curvePoints.begin());
         x1 = curvePoints[0];
         y1 = curvePoints[1];
         cx1 = curvePoints[2];
         cy1 = curvePoints[3];
         cx2 = curvePoints[4];
         cy2 = curvePoints[5];
         x2 = curvePoints[6];
         y2 = curvePoints[7];
         tmpx = (x1 - cx1 * 2 + cx2) * segmentDdf;
         tmpy = (y1 - cy1 * 2 + cy2) * segmentDdf;
         dddfx = ((cx1 - cx2) * 3 - x1 + x2) * segmentDddf;
         dddfy = ((cy1 - cy2) * 3 - y1 + y2) * segmentDddf;
         ddfx = tmpx * 2 + dddfx;
         ddfy = tmpy * 2 + dddfy;
         dfx = (cx1 - x1) * segmentDf + tmpx + dddfx * oneSixth;
         dfy = (cy1 - y1) * segmentDf + tmpy + dddfy * oneSixth;
         curveLength = std::sqrt(dfx * dfx + dfy * dfy);
         segments[0] = curveLength;
         for (int s = 1; s < segmentCount - 2; ++s)
         {
            dfx += ddfx;
            dfy += ddfy;
            ddfx += dddfx;
            ddfy += dddfy;
            curveLength += std::sqrt(dfx * dfx + dfy * dfy);
            segments[s] = curveLength;
         }
         dfx += ddfx;
         dfy += ddfy;
         curveLength += std::sqrt(dfx * dfx + dfy * dfy);
         segments[segmentCount - 2] = curveLength;
         dfx += ddfx + dddfx;
         dfy += ddfy + dddfy;
         curveLength += std::sqrt(dfx * dfx + dfy * dfy);
         segments[segmentCount - 1] = curveLength;
         segment = 0;
      }

      p *= curveLength;
      for (;; ++segment)
      {
         const double length = segments[segment];
         if (p > length)
         {
            continue;
         }
         if (segment == 0)
         {
            p /= length;
         }
         else
         {
            const double prev = segments[segment - 1];
            p = segment + (p - prev) / (length - prev);
         }
         break;
      }
      addCurvePosition(p * segmentFraction, curvePoints.data(), &out[o], tangents || ((i > 0) && (space < epsilon)));
   }
   return out;
}

double setupLengthInWorld(const Affine& bone, double setupLength)
{
   return std::hypot(setupLength * bone.a, setupLength * bone.c);
}

// The distances between the bones along the path, before the spacing mode's multiplier; the
// first is always 0. `lengths` receives each bone's world length for chain scale.
Floats boneSpaces(const Rig& rig, const PathConstraintData& data, double spacing, const std::vector<Affine>& world, Floats& lengths)
{
   const bool isTangent = data.rotateMode == PathRotateMode::Tangent;
   const bool isScaling = data.rotateMode == PathRotateMode::ChainScale;
   const int boneCount = static_cast<int>(data.bones.size());
   const int spacesCount = isTangent ? boneCount : boneCount + 1;
   Floats spaces(spacesCount, 0.0);
   lengths.assign(boneCount, 0.0);
   switch (data.spacingMode)
   {
      case PathSpacingMode::Percent:
         if (isScaling)
         {
            for (int i = 0; i < spacesCount - 1; ++i)
            {
               lengths[i] = setupLengthInWorld(world[data.bones[i]], rig.bones[data.bones[i]].length);
            }
         }
         std::fill(spaces.begin() + 1, spaces.end(), spacing);
         break;
      case PathSpacingMode::Proportional:
      {
         double sum = 0;
         for (int i = 0; i < spacesCount - 1;)
         {
            const int bone = data.bones[i];
            const double setupLength = rig.bones[bone].length;
            if (setupLength < epsilon)
            {
               lengths[i] = 0;
               spaces[++i] = spacing;
               continue;
            }
            const double length = setupLengthInWorld(world[bone], setupLength);
            lengths[i] = length;
            spaces[++i] = length;
            sum += length;
         }
         if (sum > 0)
         {
            sum = spacesCount / sum * spacing;
            for (int i = 1; i < spacesCount; ++i)
            {
               spaces[i] *= sum;
            }
         }
         break;
      }
      case PathSpacingMode::Length:
      case PathSpacingMode::Fixed:
      {
         const bool isLengthSpacing = data.spacingMode == PathSpacingMode::Length;
         for (int i = 0; i < spacesCount - 1;)
         {
            const int bone = data.bones[i];
            const double setupLength = rig.bones[bone].length;
            if (setupLength < epsilon)
            {
               lengths[i] = 0;
               spaces[++i] = spacing;
               continue;
            }
            const double length = setupLengthInWorld(world[bone], setupLength);
            lengths[i] = length;
            spaces[++i] = (isLengthSpacing ? setupLength + spacing : spacing) * length / setupLength;
         }
         break;
      }
   }
   return spaces;
}

Floats flattened(const std::vector<Vec2>& points)
{
   Floats floats;
   floats.reserve(points.size() * floatsPerVertex);
   for (const Vec2& p : points)
   {
      floats.push_back(p.x);
      floats.push_back(p.y);
   }
   return floats;
}
}  // namespace

std::vector<Affine> solvePathConstraint(
   const Rig& rig,
   const PathConstraintData& data,
   const PathValue& value,
   const PathAttachment& path,
   const std::vector<Vec2>& pathVertices,
   const std::vector<Affine>& bones,
   int targetBone
)
{
   std::vector<Affine> result;
   for (int bone : data.bones)
   {
      result.push_back(bones[bone]);
   }
   const PathMix& mix = value.mix;
   const bool hasEnoughVertices = static_cast<int>(pathVertices.size()) >= (2 * verticesPerPathPoint);
   if (((mix.rotate == 0) && (mix.x == 0) && (mix.y == 0)) || data.bones.empty() || !hasEnoughVertices)
   {
      return result;
   }
   const bool tangents = data.rotateMode == PathRotateMode::Tangent;
   const bool scale = data.rotateMode == PathRotateMode::ChainScale;
   Floats lengths;
   const Floats spaces = boneSpaces(rig, data, value.spacing, bones, lengths);
   const Floats vertices = flattened(pathVertices);
   const Floats positions = path.constantSpeed ? positionsAtConstantSpeed(data, path, vertices, value.position, spaces, tangents)
                                               : positionsByStoredLengths(data, path, vertices, value.position, spaces, tangents);

   double boneX = positions[0];
   double boneY = positions[1];
   double offsetRotation = data.offsetRotation;
   bool tip = false;
   if (offsetRotation == 0)
   {
      tip = data.rotateMode == PathRotateMode::Chain;
   }
   else
   {
      const double radians = degreesToRadians(1.0);
      offsetRotation *= (bones[targetBone].determinant() > 0) ? radians : -radians;
   }
   for (size_t i = 0, p = floatsPerPlacement; i < result.size(); ++i, p += floatsPerPlacement)
   {
      Affine& bone = result[i];
      bone.tx += (boneX - bone.tx) * mix.x;
      bone.ty += (boneY - bone.ty) * mix.y;
      const double x = positions[p];
      const double y = positions[p + 1];
      const double dx = x - boneX;
      const double dy = y - boneY;
      if (scale)
      {
         const double length = lengths[i];
         if (length >= epsilon)
         {
            const double s = (std::sqrt(dx * dx + dy * dy) / length - 1) * mix.rotate + 1;
            bone.a *= s;
            bone.c *= s;
         }
      }
      boneX = x;
      boneY = y;
      if (mix.rotate <= 0)
      {
         continue;
      }
      const double a = bone.a, b = bone.b, c = bone.c, d = bone.d;
      double r = 0;
      if (tangents)
      {
         r = positions[p - 1];
      }
      else if (spaces[i + 1] < epsilon)
      {
         r = positions[p + 2];
      }
      else
      {
         r = std::atan2(dy, dx);
      }
      r -= std::atan2(c, a);
      if (tip)
      {
         const double cs = std::cos(r);
         const double sn = std::sin(r);
         const double length = rig.bones[data.bones[i]].length;
         boneX += (length * (cs * a - sn * c) - dx) * mix.rotate;
         boneY += (length * (sn * a + cs * c) - dy) * mix.rotate;
      }
      else
      {
         r += offsetRotation;
      }
      if (r > pi)
      {
         r -= 2 * pi;
      }
      else if (r < -pi)
      {
         r += 2 * pi;
      }
      r *= mix.rotate;
      const double cs = std::cos(r);
      const double sn = std::sin(r);
      bone.a = cs * a - sn * c;
      bone.b = cs * b - sn * d;
      bone.c = sn * a + cs * c;
      bone.d = sn * b + cs * d;
   }
   return result;
}
