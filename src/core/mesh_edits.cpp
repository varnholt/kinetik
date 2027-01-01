#include "core/mesh_edits.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

#include "core/mesh_binding.h"
#include "core/mesh_generation.h"
#include "core/mesh_weights.h"
#include "core/rasterizer.h"

namespace
{
constexpr double barycentricTolerance = 1e-9;
constexpr int minimumOutlinePoints = 3;

// A spot on a triangle: its three corners and how much each counts (they add up to 1; outside the
// triangle some are negative).
struct Blend
{
   std::array<int, 3> points{};
   std::array<double, 3> shares{};
};

std::array<double, 3> barycentric(Vec2 p, Vec2 a, Vec2 b, Vec2 c)
{
   const double area = ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
   if (std::abs(area) <= barycentricTolerance)
   {
      return {1, 0, 0};
   }
   const double shareB = (((p.x - a.x) * (c.y - a.y)) - ((p.y - a.y) * (c.x - a.x))) / area;
   const double shareC = (((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x))) / area;
   return {1 - shareB - shareC, shareB, shareC};
}

// How far outside a triangle the spot with these shares is (0 inside).
double outsideBy(const std::array<double, 3>& shares)
{
   return -std::min({shares[0], shares[1], shares[2], 0.0});
}

// The triangle of `corners` (points per mesh point) holding `spot`, or the one it is least
// outside of; nullopt for a mesh without triangles.
std::optional<Blend> blendAt(const std::vector<int>& triangles, const std::vector<Vec2>& corners, Vec2 spot)
{
   std::optional<Blend> best;
   double bestOutside = std::numeric_limits<double>::max();
   for (size_t t = 0; (t + 2) < triangles.size(); t += 3)
   {
      const std::array<int, 3> points{triangles[t], triangles[t + 1], triangles[t + 2]};
      const std::array<double, 3> shares = barycentric(spot, corners[points[0]], corners[points[1]], corners[points[2]]);
      const double outside = outsideBy(shares);
      if (outside < bestOutside)
      {
         bestOutside = outside;
         best = Blend{points, shares};
      }
   }
   return best;
}

template <typename Value>
Value blended(const Blend& blend, const std::vector<Value>& values)
{
   Value result{};
   for (int corner = 0; corner < 3; ++corner)
   {
      result = result + (values[blend.points[corner]] * blend.shares[corner]);
   }
   return result;
}

// Inner spots blend their three corners; spots outside take the nearest corner's value, so
// nothing is pushed further than any point was.
Blend clampedOutside(Blend blend)
{
   if (outsideBy(blend.shares) <= barycentricTolerance)
   {
      return blend;
   }
   const auto nearest = std::ranges::max_element(blend.shares) - blend.shares.begin();
   blend.shares = {0, 0, 0};
   blend.shares[nearest] = 1;
   return blend;
}

void bindPointAt(const WorldPose& world, std::vector<BoneInfluence>& influences, Vec2 point)
{
   for (BoneInfluence& influence : influences)
   {
      influence.position = world.bones[influence.bone].inverse().apply(point);
   }
}

void retriangulate(const Rig& rig, Mesh& mesh)
{
   if (const auto triangles = triangulate(meshWorldPoints(mesh, setupWorld(rig)), mesh.hullLength))
   {
      mesh.triangles = *triangles;
      mesh.edges.clear();
   }
}

// The affine map that best takes `from` onto `to` (least squares); exact when one exists.
Affine fittedAffine(const std::vector<Vec2>& from, const std::vector<Vec2>& to)
{
   double suu = 0, suv = 0, su = 0, svv = 0, sv = 0, n = 0;
   double sux = 0, svx = 0, sx = 0, suy = 0, svy = 0, sy = 0;
   for (size_t i = 0; i < from.size(); ++i)
   {
      const Vec2 f = from[i];
      const Vec2 t = to[i];
      suu += f.x * f.x;
      suv += f.x * f.y;
      su += f.x;
      svv += f.y * f.y;
      sv += f.y;
      n += 1;
      sux += f.x * t.x;
      svx += f.y * t.x;
      sx += t.x;
      suy += f.x * t.y;
      svy += f.y * t.y;
      sy += t.y;
   }
   // Cramer's rule on the normal equations [suu suv su; suv svv sv; su sv n] * [a b c] = right side.
   auto determinant = [](double a, double b, double c, double d, double e, double f, double g, double h, double i)
   { return (a * ((e * i) - (f * h))) - (b * ((d * i) - (f * g))) + (c * ((d * h) - (e * g))); };
   const double base = determinant(suu, suv, su, suv, svv, sv, su, sv, n);
   if (std::abs(base) <= barycentricTolerance)
   {
      return {};
   }
   auto solve = [&](double ru, double rv, double r)
   {
      return std::array<double, 3>{
         determinant(ru, suv, su, rv, svv, sv, r, sv, n) / base,
         determinant(suu, ru, su, suv, rv, sv, su, r, n) / base,
         determinant(suu, suv, ru, suv, svv, rv, su, sv, r) / base
      };
   };
   const std::array<double, 3> x = solve(sux, svx, sx);
   const std::array<double, 3> y = solve(suy, svy, sy);
   return {x[0], x[1], y[0], y[1], x[2], y[2]};
}

Mesh meshFromLayout(const MeshLayout& layout, const Image& image, const Affine& pictureToBone, int bone)
{
   Mesh mesh;
   for (const Vec2& pixel : layout.points)
   {
      mesh.uvs.push_back({pixel.x / image.width, pixel.y / image.height});
      mesh.influences.push_back({{bone, pictureToBone.apply(pixel), 1.0}});
   }
   mesh.triangles = layout.triangles;
   mesh.hullLength = layout.hullLength;
   return mesh;
}

// Image pixels to the space of the part's bone: as the whole picture is placed, or as its mesh
// lays the picture out.
Affine pictureToBone(const Rig& rig, int slot, const RegionAttachment& attachment, const Image& image)
{
   if (!attachment.mesh)
   {
      return attachmentToCanvas(attachment, image, Affine{}, Affine{});
   }
   const WorldPose world = setupWorld(rig);
   const Affine toBone = world.bones[rig.slots[slot].bone].inverse();
   std::vector<Vec2> pixels;
   std::vector<Vec2> places;
   const std::vector<Vec2> points = meshWorldPoints(*attachment.mesh, world);
   for (int i = 0; i < attachment.mesh->pointCount(); ++i)
   {
      pixels.push_back({attachment.mesh->uvs[i].x * image.width, attachment.mesh->uvs[i].y * image.height});
      places.push_back(toBone.apply(points[i]));
   }
   return fittedAffine(pixels, places);
}

// Each point's push on one deform key, in rig space of the setup pose.
std::vector<Vec2> pointPushes(const Mesh& mesh, const WorldPose& world, const VertexOffsets& offsets)
{
   std::vector<Vec2> pushes;
   size_t index = 0;
   for (const auto& influences : mesh.influences)
   {
      Vec2 push;
      for (const BoneInfluence& influence : influences)
      {
         push = push + (world.bones[influence.bone].applyToDirection(offsets[index++]) * influence.weight);
      }
      pushes.push_back(push);
   }
   return pushes;
}

// The offsets that push every point of `mesh` by `pushes` (rig space of the setup pose).
VertexOffsets offsetsFor(const Mesh& mesh, const WorldPose& world, const std::vector<Vec2>& pushes)
{
   VertexOffsets offsets;
   for (size_t point = 0; point < mesh.influences.size(); ++point)
   {
      for (const BoneInfluence& influence : mesh.influences[point])
      {
         offsets.push_back(world.bones[influence.bone].inverse().applyToDirection(pushes[point]));
      }
   }
   return offsets;
}

// The weights of the points around a spot on the picture, blended.
std::vector<BoneInfluence> weightsAtSpot(const Mesh& mesh, Vec2 spot)
{
   const std::optional<Blend> blend = blendAt(mesh.triangles, mesh.uvs, spot);
   if (!blend)
   {
      return mesh.influences.empty() ? std::vector<BoneInfluence>{} : mesh.influences.front();
   }
   const Blend inside = clampedOutside(*blend);
   std::map<int, double> weights;
   for (int corner = 0; corner < 3; ++corner)
   {
      for (const BoneInfluence& influence : mesh.influences[inside.points[corner]])
      {
         weights[influence.bone] += influence.weight * inside.shares[corner];
      }
   }
   std::vector<BoneInfluence> influences;
   for (const auto& [bone, weight] : weights)
   {
      if (weight > 0)
      {
         influences.push_back({bone, {}, weight});
      }
   }
   normalizeWeights(influences);
   return influences;
}
}  // namespace

RegionAttachment* shownAttachment(Rig& rig, int slot, const std::string& name, int skin)
{
   if ((skin >= 0) && (skin < static_cast<int>(rig.skins.size())))
   {
      for (SkinAttachment& entry : rig.skins[skin].attachments)
      {
         if ((entry.slot == slot) && (entry.attachment.name == name))
         {
            return &entry.attachment;
         }
      }
   }
   if ((slot < 0) || (slot >= static_cast<int>(rig.slots.size())))
   {
      return nullptr;
   }
   auto& attachments = rig.slots[slot].attachments;
   const auto it = std::ranges::find(attachments, name, &RegionAttachment::name);
   return (it == attachments.end()) ? nullptr : &*it;
}

Mesh meshFromPicture(const RegionAttachment& placement, const Image& image, int bone, double detail)
{
   return meshFromLayout(generateMeshLayout(image, detail), image, attachmentToCanvas(placement, image, Affine{}, Affine{}), bone);
}

void makeBendable(Project& project, int slot, RegionAttachment& attachment, double detail)
{
   const Image* image = project.image(attachment.imageName());
   if ((image == nullptr) || image->isEmpty())
   {
      return;
   }
   Rig& rig = project.spine.rig;
   // Placed by the map the old mesh lays the picture out with, the new mesh shows it in the same place.
   const Affine toBone = pictureToBone(rig, slot, attachment, *image);
   Mesh mesh = meshFromLayout(generateMeshLayout(*image, detail), *image, toBone, rig.slots[slot].bone);
   if (attachment.mesh)
   {
      const WorldPose world = setupWorld(rig);
      const std::vector<Vec2> places = meshWorldPoints(mesh, world);
      for (int point = 0; point < mesh.pointCount(); ++point)
      {
         std::vector<BoneInfluence> influences = weightsAtSpot(*attachment.mesh, mesh.uvs[point]);
         if (!influences.empty())
         {
            bindPointAt(world, influences, places[point]);
            mesh.influences[point] = std::move(influences);
         }
      }
      carryDeformKeys(project, slot, attachment.name, *attachment.mesh, mesh);
   }
   else
   {
      autoWeights(rig, slot, mesh);
   }
   mesh.detail = detail;
   attachment.mesh = std::move(mesh);
   attachment.link.reset();
   syncLinkedMeshes(rig);
}

void makeRigid(Project& project, int slot, RegionAttachment& attachment)
{
   const std::string name = attachment.name;
   for (Animation& animation : project.spine.animations)
   {
      std::erase_if(animation.deforms, [&](const auto& entry) { return (entry.first.slot == slot) && (entry.first.attachment == name); });
   }
   // Parts in other skins that shared this mesh become plain pictures too.
   for (Skin& skin : project.spine.rig.skins)
   {
      for (SkinAttachment& entry : skin.attachments)
      {
         if (entry.attachment.link && (linkedSlot(project.spine.rig, entry.slot, *entry.attachment.link) == slot) &&
             (entry.attachment.link->parent == name))
         {
            entry.attachment.mesh.reset();
            entry.attachment.link.reset();
         }
      }
   }
   attachment.mesh.reset();
   attachment.link.reset();
}

Vec2 pictureSpotAt(const Rig& rig, const Mesh& mesh, Vec2 point)
{
   const std::optional<Blend> blend = blendAt(mesh.triangles, meshWorldPoints(mesh, setupWorld(rig)), point);
   if (!blend)
   {
      return {};
   }
   const Vec2 spot = blended(*blend, mesh.uvs);
   return {std::clamp(spot.x, 0.0, 1.0), std::clamp(spot.y, 0.0, 1.0)};
}

void movePointOnPicture(const Rig& rig, Mesh& mesh, const Mesh& before, int index, Vec2 target)
{
   const WorldPose world = setupWorld(rig);
   // The spot is kept on the picture; the point goes where the picture shows that spot.
   const Vec2 spot = pictureSpotAt(rig, before, target);
   const std::optional<Blend> onPicture = blendAt(before.triangles, before.uvs, spot);
   const Vec2 placed = onPicture ? blended(*onPicture, meshWorldPoints(before, world)) : target;
   mesh.uvs[index] = spot;
   bindPointAt(world, mesh.influences[index], placed);
   retriangulate(rig, mesh);
   mesh.detail.reset();
}

int addPoint(const Rig& rig, Mesh& mesh, Vec2 target)
{
   const WorldPose world = setupWorld(rig);
   const std::optional<Blend> blend = blendAt(mesh.triangles, meshWorldPoints(mesh, world), target);
   if (!blend || (outsideBy(blend->shares) > barycentricTolerance))
   {
      return -1;
   }
   const Vec2 spot = blended(*blend, mesh.uvs);
   std::vector<BoneInfluence> influences = weightsAtSpot(mesh, spot);
   bindPointAt(world, influences, target);
   mesh.uvs.push_back(spot);
   mesh.influences.push_back(std::move(influences));
   retriangulate(rig, mesh);
   mesh.detail.reset();
   return mesh.pointCount() - 1;
}

bool removePoint(const Rig& rig, Mesh& mesh, int index)
{
   const bool isOutline = index < mesh.hullLength;
   if ((index < 0) || (index >= mesh.pointCount()) || (isOutline && (mesh.hullLength <= minimumOutlinePoints)))
   {
      return false;
   }
   Mesh changed = mesh;
   changed.uvs.erase(changed.uvs.begin() + index);
   changed.influences.erase(changed.influences.begin() + index);
   changed.hullLength -= isOutline ? 1 : 0;
   const auto triangles = triangulate(meshWorldPoints(changed, setupWorld(rig)), changed.hullLength);
   if (!triangles)
   {
      return false;
   }
   changed.triangles = *triangles;
   changed.edges.clear();
   changed.detail.reset();
   mesh = std::move(changed);
   return true;
}

void carryDeformKeys(Project& project, int slot, const std::string& name, const Mesh& before, const Mesh& after)
{
   const WorldPose world = setupWorld(project.spine.rig);
   std::vector<Blend> spots;
   for (const Vec2& spot : after.uvs)
   {
      const std::optional<Blend> blend = blendAt(before.triangles, before.uvs, spot);
      spots.push_back(blend ? clampedOutside(*blend) : Blend{});
   }
   for (Animation& animation : project.spine.animations)
   {
      for (auto& [target, keys] : animation.deforms)
      {
         if ((target.slot != slot) || (target.attachment != name))
         {
            continue;
         }
         for (auto& key : keys)
         {
            if (static_cast<int>(key.value.size()) != before.influenceCount())
            {
               key.value.clear();
               continue;
            }
            const std::vector<Vec2> pushes = pointPushes(before, world, key.value);
            std::vector<Vec2> carried;
            for (const Blend& spot : spots)
            {
               carried.push_back(blended(spot, pushes));
            }
            key.value = offsetsFor(after, world, carried);
         }
      }
   }
}

void renameSkinOfMeshes(Project& project, const std::string& from, const std::string& to)
{
   for (Animation& animation : project.spine.animations)
   {
      std::map<DeformTarget, Keys<VertexOffsets>> renamed;
      for (auto& [target, keys] : animation.deforms)
      {
         DeformTarget changed = target;
         if (changed.skin == from)
         {
            changed.skin = to;
         }
         renamed[changed] = std::move(keys);
      }
      animation.deforms = std::move(renamed);
      std::map<DeformTarget, Keys<SequenceKey>> renamedSequences;
      for (auto& [target, keys] : animation.sequences)
      {
         DeformTarget changed = target;
         if (changed.skin == from)
         {
            changed.skin = to;
         }
         renamedSequences[changed] = std::move(keys);
      }
      animation.sequences = std::move(renamedSequences);
   }
   Rig& rig = project.spine.rig;
   auto rename = [&](RegionAttachment& attachment)
   {
      if (attachment.link && (attachment.link->skin == from))
      {
         attachment.link->skin = to;
      }
   };
   for (SlotData& slot : rig.slots)
   {
      std::ranges::for_each(slot.attachments, rename);
   }
   for (Skin& skin : rig.skins)
   {
      for (SkinAttachment& entry : skin.attachments)
      {
         rename(entry.attachment);
      }
   }
}
