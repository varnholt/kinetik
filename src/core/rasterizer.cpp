#include "core/rasterizer.h"

#include <algorithm>
#include <array>
#include <cmath>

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
      drawImage(*image, attachmentToCanvas(*attachment, *image, world.bones[rig.slots[s].bone], options.view), color, canvas);
   }
}
