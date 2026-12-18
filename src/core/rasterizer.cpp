#include "core/rasterizer.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/mesh_binding.h"

namespace
{
struct Premultiplied
{
   float r = 0;
   float g = 0;
   float b = 0;
   float a = 0;
};

Premultiplied premultiplied(const Rgba& p)
{
   const float a = p.a / 255.0f;
   return {p.r * a, p.g * a, p.b * a, a};
}

Premultiplied sampleBilinear(const Image& image, double u, double v)
{
   // Pixel centres sit at +0.5.
   const double x = u - 0.5;
   const double y = v - 0.5;
   const int x0 = static_cast<int>(std::floor(x));
   const int y0 = static_cast<int>(std::floor(y));
   const float fx = static_cast<float>(x - x0);
   const float fy = static_cast<float>(y - y0);

   auto texel = [&image](int px, int py) -> Premultiplied
   {
      if ((px < 0) || (py < 0) || (px >= image.width) || (py >= image.height))
      {
         return {};
      }
      return premultiplied(image.at(px, py));
   };
   const Premultiplied p00 = texel(x0, y0);
   const Premultiplied p10 = texel(x0 + 1, y0);
   const Premultiplied p01 = texel(x0, y0 + 1);
   const Premultiplied p11 = texel(x0 + 1, y0 + 1);
   auto mix = [&](float a00, float a10, float a01, float a11)
   { return (a00 * (1 - fx) + a10 * fx) * (1 - fy) + (a01 * (1 - fx) + a11 * fx) * fy; };
   return {
      mix(p00.r, p10.r, p01.r, p11.r), mix(p00.g, p10.g, p01.g, p11.g), mix(p00.b, p10.b, p01.b, p11.b), mix(p00.a, p10.a, p01.a, p11.a)
   };
}

void compositeOver(Rgba& target, const Premultiplied& source)
{
   if (source.a <= 0.0f)
   {
      return;
   }
   const Premultiplied t = premultiplied(target);
   const float inverse = 1.0f - source.a;
   const float outA = source.a + t.a * inverse;
   const float r = source.r + t.r * inverse;
   const float g = source.g + t.g * inverse;
   const float b = source.b + t.b * inverse;
   auto channel = [outA](float premultipliedValue)
   { return static_cast<uint8_t>(std::clamp(premultipliedValue / std::max(outA, 1e-6f), 0.0f, 255.0f) + 0.5f); };
   target = {channel(r), channel(g), channel(b), static_cast<uint8_t>(std::clamp(outA * 255.0f + 0.5f, 0.0f, 255.0f))};
}

// Spine's slot colour: the colour multiplies the pixel, its alpha fades it.
Premultiplied tinted(const Premultiplied& p, const Color& color)
{
   const float alpha = static_cast<float>(color.a);
   const float r = static_cast<float>(color.r) * alpha;
   const float g = static_cast<float>(color.g) * alpha;
   const float b = static_cast<float>(color.b) * alpha;
   return {p.r * r, p.g * g, p.b * b, p.a * alpha};
}

void drawImage(const Image& image, const Affine& imageToCanvas, const Color& color, Image& canvas)
{
   const std::array<Vec2, 4> corners{
      imageToCanvas.apply({0, 0}),
      imageToCanvas.apply({static_cast<double>(image.width), 0}),
      imageToCanvas.apply({0, static_cast<double>(image.height)}),
      imageToCanvas.apply({static_cast<double>(image.width), static_cast<double>(image.height)}),
   };
   double minX = corners[0].x;
   double maxX = corners[0].x;
   double minY = corners[0].y;
   double maxY = corners[0].y;
   for (const Vec2& c : corners)
   {
      minX = std::min(minX, c.x);
      maxX = std::max(maxX, c.x);
      minY = std::min(minY, c.y);
      maxY = std::max(maxY, c.y);
   }
   const int x0 = std::max(0, static_cast<int>(std::floor(minX)) - 1);
   const int y0 = std::max(0, static_cast<int>(std::floor(minY)) - 1);
   const int x1 = std::min(canvas.width, static_cast<int>(std::ceil(maxX)) + 1);
   const int y1 = std::min(canvas.height, static_cast<int>(std::ceil(maxY)) + 1);

   const Affine canvasToImage = imageToCanvas.inverse();
   for (int y = y0; y < y1; ++y)
   {
      for (int x = x0; x < x1; ++x)
      {
         const Vec2 uv = canvasToImage.apply({x + 0.5, y + 0.5});
         if ((uv.x < -1) || (uv.y < -1) || (uv.x > image.width + 1) || (uv.y > image.height + 1))
         {
            continue;
         }
         const Premultiplied sample = sampleBilinear(image, uv.x, uv.y);
         compositeOver(canvas.at(x, y), color.isWhite() ? sample : tinted(sample, color));
      }
   }
}
// The signed area test of `p` against the edge from `a` to `b`, computed the same way for both
// triangles that share the edge, so a pixel centre on it is counted by exactly one of them.
struct EdgeTest
{
   Vec2 from;
   Vec2 to;
   bool isFlipped = false;  // the edge runs the other way round in this triangle

   EdgeTest(Vec2 a, Vec2 b)
   {
      isFlipped = (b.x < a.x) || ((b.x == a.x) && (b.y < a.y));
      from = isFlipped ? b : a;
      to = isFlipped ? a : b;
   }

   bool holds(Vec2 p) const
   {
      const double side = ((to.x - from.x) * (p.y - from.y)) - ((to.y - from.y) * (p.x - from.x));
      return isFlipped ? (side < 0) : (side >= 0);
   }
};

// Draws one textured triangle: canvas corners and the image pixels they show.
void drawTriangle(const Image& image, std::array<Vec2, 3> corners, std::array<Vec2, 3> texels, const Color& color, Image& canvas)
{
   const Vec2 e1 = corners[1] - corners[0];
   const Vec2 e2 = corners[2] - corners[0];
   const double area = (e1.x * e2.y) - (e1.y * e2.x);
   if (std::abs(area) <= Affine::singularDeterminant)
   {
      return;
   }
   if (area < 0)
   {
      std::swap(corners[1], corners[2]);
      std::swap(texels[1], texels[2]);
   }
   // Canvas to image: texel = t0 + [t1 - t0, t2 - t0] * inverse([c1 - c0, c2 - c0]) * (p - c0).
   Affine cornerFrame;
   cornerFrame.a = corners[1].x - corners[0].x;
   cornerFrame.b = corners[2].x - corners[0].x;
   cornerFrame.c = corners[1].y - corners[0].y;
   cornerFrame.d = corners[2].y - corners[0].y;
   Affine texelFrame;
   texelFrame.a = texels[1].x - texels[0].x;
   texelFrame.b = texels[2].x - texels[0].x;
   texelFrame.c = texels[1].y - texels[0].y;
   texelFrame.d = texels[2].y - texels[0].y;
   const Affine canvasToImage = Affine::translation(texels[0]) * texelFrame * cornerFrame.inverse() * Affine::translation(Vec2{} - corners[0]);
   const std::array<EdgeTest, 3> edges{EdgeTest(corners[0], corners[1]), EdgeTest(corners[1], corners[2]), EdgeTest(corners[2], corners[0])};
   const double minX = std::min({corners[0].x, corners[1].x, corners[2].x});
   const double maxX = std::max({corners[0].x, corners[1].x, corners[2].x});
   const double minY = std::min({corners[0].y, corners[1].y, corners[2].y});
   const double maxY = std::max({corners[0].y, corners[1].y, corners[2].y});
   const int x0 = std::max(0, static_cast<int>(std::floor(minX)));
   const int y0 = std::max(0, static_cast<int>(std::floor(minY)));
   const int x1 = std::min(canvas.width, static_cast<int>(std::ceil(maxX)) + 1);
   const int y1 = std::min(canvas.height, static_cast<int>(std::ceil(maxY)) + 1);
   for (int y = y0; y < y1; ++y)
   {
      for (int x = x0; x < x1; ++x)
      {
         const Vec2 centre{x + 0.5, y + 0.5};
         if (!edges[0].holds(centre) || !edges[1].holds(centre) || !edges[2].holds(centre))
         {
            continue;
         }
         const Vec2 uv = canvasToImage.apply(centre);
         const Premultiplied sample = sampleBilinear(image, uv.x, uv.y);
         compositeOver(canvas.at(x, y), color.isWhite() ? sample : tinted(sample, color));
      }
   }
}

// Draws a mesh: its picture over its triangles, wherever their points are on this pose.
void drawMesh(const Image& image, const Mesh& mesh, const std::vector<Vec2>& points, const Affine& view, const Color& color, Image& canvas)
{
   for (size_t t = 0; (t + 2) < mesh.triangles.size(); t += 3)
   {
      std::array<Vec2, 3> corners;
      std::array<Vec2, 3> texels;
      for (size_t corner = 0; corner < 3; ++corner)
      {
         const int point = mesh.triangles[t + corner];
         corners[corner] = view.apply(points[point]);
         texels[corner] = {mesh.uvs[point].x * image.width, mesh.uvs[point].y * image.height};
      }
      drawTriangle(image, corners, texels, color, canvas);
   }
}
}  // namespace

Affine attachmentToCanvas(const RegionAttachment& attachment, const Image& image, const Affine& boneWorld, const Affine& view)
{
   // Image pixels (y down, origin top-left) to attachment space (y up, centred).
   Affine imageToAttachment;
   imageToAttachment.a = attachment.width / std::max(image.width, 1);
   imageToAttachment.d = -attachment.height / std::max(image.height, 1);
   imageToAttachment.tx = -attachment.width / 2.0;
   imageToAttachment.ty = attachment.height / 2.0;
   const Affine attachmentToBone = Affine::fromTransform(attachment.position, attachment.rotation, attachment.scale);
   return view * boneWorld * attachmentToBone * imageToAttachment;
}

void renderPose(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   const ImageLookup& images,
   const RenderOptions& options,
   Image& canvas
)
{
   const int slotCount = static_cast<int>(rig.slots.size());
   const DrawOrder order = completeDrawOrder(pose.drawOrder, slotCount);
   for (int slot : order)
   {
      const size_t s = static_cast<size_t>(slot);
      if ((slot == options.hiddenSlot) || (s >= pose.attachments.size()) || !pose.attachments[s])
      {
         continue;
      }
      const RegionAttachment* attachment = rig.resolveAttachment(slot, *pose.attachments[s], options.skin);
      if (attachment == nullptr)
      {
         continue;
      }
      const Image* image = images(attachment->imageName());
      if ((image == nullptr) || image->isEmpty())
      {
         continue;
      }
      const Color color = (s < pose.colors.size()) ? pose.colors[s] : Color{};
      if (attachment->mesh)
      {
         const VertexOffsets offsets = poseDeformOf(rig, pose, slot, options.skin, *attachment);
         drawMesh(*image, *attachment->mesh, meshWorldPoints(*attachment->mesh, world, offsets), options.view, color, canvas);
         continue;
      }
      drawImage(*image, attachmentToCanvas(*attachment, *image, world.bones[rig.slots[s].bone], options.view), color, canvas);
   }
}
