#include "core/rasterizer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <optional>
#include <thread>
#include <vector>

#include "core/clipping.h"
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

// Additive light adds to what is behind; on empty canvas it is laid on like a normal part, so
// exported frames with a clear background keep the glow.
void compositeAdditive(Rgba& target, const Premultiplied& source)
{
   if (source.a <= 0.0f)
   {
      return;
   }
   const Premultiplied t = premultiplied(target);
   const float outA = source.a + t.a * (1.0f - source.a);
   auto channel = [outA](float sum) { return static_cast<uint8_t>(std::clamp(sum / std::max(outA, 1e-6f), 0.0f, 255.0f) + 0.5f); };
   target = {
      channel(source.r + t.r),
      channel(source.g + t.g),
      channel(source.b + t.b),
      static_cast<uint8_t>(std::clamp(outA * 255.0f + 0.5f, 0.0f, 255.0f))
   };
}

// Multiply and screen as image editors mix them (the W3C compositing formulas): where both
// cover, the colours are mixed; where only one covers, it shows as it is.
void compositeMixed(Rgba& target, const Premultiplied& source, BlendMode blend)
{
   if (source.a <= 0.0f)
   {
      return;
   }
   const Premultiplied t = premultiplied(target);
   const float outA = source.a + t.a * (1.0f - source.a);
   auto mixed = [&](float s, float d)
   {
      const float sn = s / 255.0f;
      const float dn = d / 255.0f;
      const float both = (blend == BlendMode::Multiply) ? (sn * dn) : ((sn * t.a) + (dn * source.a) - (sn * dn));
      return 255.0f * (both + sn * (1.0f - t.a) + dn * (1.0f - source.a));
   };
   auto channel = [outA](float value) { return static_cast<uint8_t>(std::clamp(value / std::max(outA, 1e-6f), 0.0f, 255.0f) + 0.5f); };
   target = {
      channel(mixed(source.r, t.r)),
      channel(mixed(source.g, t.g)),
      channel(mixed(source.b, t.b)),
      static_cast<uint8_t>(std::clamp(outA * 255.0f + 0.5f, 0.0f, 255.0f)),
   };
}

// Spine's slot colour: the colour multiplies the pixel, its alpha fades it.
Premultiplied tinted(const Premultiplied& p, const Color& color, const std::optional<Color>& dark)
{
   const float alpha = static_cast<float>(color.a);
   if (dark)
   {
      // In premultiplied space a white channel is 255 times coverage.
      const auto channel = [&](float value, double light, double shadow)
      { return (value * static_cast<float>(light) + (255.0f * p.a - value) * static_cast<float>(shadow)) * alpha; };
      return {channel(p.r, color.r, dark->r), channel(p.g, color.g, dark->g), channel(p.b, color.b, dark->b), p.a * alpha};
   }
   const float r = static_cast<float>(color.r) * alpha;
   const float g = static_cast<float>(color.g) * alpha;
   const float b = static_cast<float>(color.b) * alpha;
   return {p.r * r, p.g * g, p.b * b, p.a * alpha};
}

// What a slot does to the pixels of its part: its colour and how they are laid on.
struct PartLook
{
   Color color;
   BlendMode blend = BlendMode::Normal;
   std::optional<Color> dark;
};

// The share of a pixel's samples inside the mask outline (canvas space); 1 without a mask.
float clipShare(const std::vector<Vec2>& clip, int x, int y, int samplesPerAxis)
{
   if (clip.empty())
   {
      return 1.0f;
   }
   const double step = 1.0 / samplesPerAxis;
   int inside = 0;
   for (int sy = 0; sy < samplesPerAxis; ++sy)
   {
      for (int sx = 0; sx < samplesPerAxis; ++sx)
      {
         inside += isInsideOutline(clip, {x + ((sx + 0.5) * step), y + ((sy + 0.5) * step)}) ? 1 : 0;
      }
   }
   return static_cast<float>(inside) / static_cast<float>(samplesPerAxis * samplesPerAxis);
}

Premultiplied scaled(const Premultiplied& p, float share)
{
   return {p.r * share, p.g * share, p.b * share, p.a * share};
}

void layOn(Rgba& target, const Premultiplied& source, const PartLook& look)
{
   const Premultiplied p = !look.dark && look.color.isWhite() ? source : tinted(source, look.color, look.dark);
   switch (look.blend)
   {
      case BlendMode::Normal:
         compositeOver(target, p);
         break;
      case BlendMode::Additive:
         compositeAdditive(target, p);
         break;
      case BlendMode::Multiply:
      case BlendMode::Screen:
         compositeMixed(target, p, look.blend);
         break;
   }
}

CanvasBounds boundsOf(const Image& image, const Affine& imageToCanvas)
{
   const std::array<Vec2, 4> corners{
      imageToCanvas.apply({0, 0}),
      imageToCanvas.apply({static_cast<double>(image.width), 0}),
      imageToCanvas.apply({0, static_cast<double>(image.height)}),
      imageToCanvas.apply({static_cast<double>(image.width), static_cast<double>(image.height)}),
   };
   CanvasBounds bounds{corners[0].x, corners[0].y, corners[0].x, corners[0].y};
   for (const Vec2& c : corners)
   {
      bounds = united(bounds, {c.x, c.y, c.x, c.y});
   }
   return bounds;
}

// The average of `samplesPerAxis` x `samplesPerAxis` samples spread evenly over the pixel.
Premultiplied sampleSpread(const Image& image, const Affine& canvasToImage, int x, int y, int samplesPerAxis)
{
   Premultiplied sum;
   const double step = 1.0 / samplesPerAxis;
   for (int sy = 0; sy < samplesPerAxis; ++sy)
   {
      for (int sx = 0; sx < samplesPerAxis; ++sx)
      {
         const Vec2 uv = canvasToImage.apply({x + (sx + 0.5) * step, y + (sy + 0.5) * step});
         const Premultiplied sample = sampleBilinear(image, uv.x, uv.y);
         sum.r += sample.r;
         sum.g += sample.g;
         sum.b += sample.b;
         sum.a += sample.a;
      }
   }
   const float count = static_cast<float>(samplesPerAxis * samplesPerAxis);
   return {sum.r / count, sum.g / count, sum.b / count, sum.a / count};
}

// A band of canvas rows, [begin, end); bands are drawn side by side on their own threads.
struct Rows
{
   int begin = 0;
   int end = 0;
};

void drawImage(
   const Image& image,
   const Affine& imageToCanvas,
   const PartLook& look,
   const std::vector<Vec2>& clip,
   int samplesPerAxis,
   Rows rows,
   Image& canvas
)
{
   const CanvasBounds bounds = boundsOf(image, imageToCanvas);
   const int x0 = std::max(0, static_cast<int>(std::floor(bounds.minX)) - 1);
   const int y0 = std::max(rows.begin, static_cast<int>(std::floor(bounds.minY)) - 1);
   const int x1 = std::min(canvas.width, static_cast<int>(std::ceil(bounds.maxX)) + 1);
   const int y1 = std::min(rows.end, static_cast<int>(std::ceil(bounds.maxY)) + 1);
   const bool isSpread = (samplesPerAxis > 1);

   const Affine canvasToImage = imageToCanvas.inverse();
   // Pixels whose centre lies further outside the image than this see none of it: one texel of
   // filtering, plus the spread of the samples over the pixel.
   const double pixelReach =
      std::max(std::abs(canvasToImage.a) + std::abs(canvasToImage.b), std::abs(canvasToImage.c) + std::abs(canvasToImage.d));
   const double reach = 1.0 + (isSpread ? pixelReach : 0.0);
   for (int y = y0; y < y1; ++y)
   {
      for (int x = x0; x < x1; ++x)
      {
         const Vec2 uv = canvasToImage.apply({x + 0.5, y + 0.5});
         if ((uv.x < -reach) || (uv.y < -reach) || (uv.x > image.width + reach) || (uv.y > image.height + reach))
         {
            continue;
         }
         const float share = clipShare(clip, x, y, samplesPerAxis);
         if (share <= 0.0f)
         {
            continue;
         }
         const Premultiplied sample =
            isSpread ? sampleSpread(image, canvasToImage, x, y, samplesPerAxis) : sampleBilinear(image, uv.x, uv.y);
         layOn(canvas.at(x, y), scaled(sample, share), look);
      }
   }
}
// The signed area test of `p` against the edge from `a` to `b`, computed the same way for both
// triangles that share the edge, so a sample on it is counted by exactly one of them.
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

// A mesh's points on the canvas and the image pixels they show.
struct MeshOnCanvas
{
   const Mesh& mesh;
   std::vector<Vec2> points;
};

CanvasBounds boundsOf(const std::vector<Vec2>& points)
{
   CanvasBounds bounds{points[0].x, points[0].y, points[0].x, points[0].y};
   for (const Vec2& p : points)
   {
      bounds = united(bounds, {p.x, p.y, p.x, p.y});
   }
   return bounds;
}

// What a mesh draws, summed per pixel before it is laid over the canvas once, so the triangles
// along a shared edge add up to the whole picture there.
class MeshCoverage
{
public:
   MeshCoverage(const CanvasBounds& bounds, Rows rows, const Image& canvas)
   {
      _x0 = std::max(0, static_cast<int>(std::floor(bounds.minX)));
      _y0 = std::max(rows.begin, static_cast<int>(std::floor(bounds.minY)));
      _x1 = std::min(canvas.width, static_cast<int>(std::ceil(bounds.maxX)) + 1);
      _y1 = std::min(rows.end, static_cast<int>(std::ceil(bounds.maxY)) + 1);
      _sums.resize(static_cast<size_t>(std::max(0, _x1 - _x0)) * static_cast<size_t>(std::max(0, _y1 - _y0)));
   }

   // Adds one triangle: canvas corners and the image pixels they show; each pixel takes
   // `samplesPerAxis` x `samplesPerAxis` samples, of which those inside the triangle count.
   void add(const Image& image, std::array<Vec2, 3> corners, std::array<Vec2, 3> texels, int samplesPerAxis)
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
      const Affine cornerFrame{
         corners[1].x - corners[0].x, corners[2].x - corners[0].x, corners[1].y - corners[0].y, corners[2].y - corners[0].y, 0, 0
      };
      const Affine texelFrame{
         texels[1].x - texels[0].x, texels[2].x - texels[0].x, texels[1].y - texels[0].y, texels[2].y - texels[0].y, 0, 0
      };
      const Affine canvasToImage =
         Affine::translation(texels[0]) * texelFrame * cornerFrame.inverse() * Affine::translation(Vec2{} - corners[0]);
      const std::array<EdgeTest, 3> edges{
         EdgeTest(corners[0], corners[1]), EdgeTest(corners[1], corners[2]), EdgeTest(corners[2], corners[0])
      };
      const int x0 = std::max(_x0, static_cast<int>(std::floor(std::min({corners[0].x, corners[1].x, corners[2].x}))));
      const int y0 = std::max(_y0, static_cast<int>(std::floor(std::min({corners[0].y, corners[1].y, corners[2].y}))));
      const int x1 = std::min(_x1, static_cast<int>(std::ceil(std::max({corners[0].x, corners[1].x, corners[2].x}))) + 1);
      const int y1 = std::min(_y1, static_cast<int>(std::ceil(std::max({corners[0].y, corners[1].y, corners[2].y}))) + 1);
      const double step = 1.0 / samplesPerAxis;
      const float share = 1.0f / static_cast<float>(samplesPerAxis * samplesPerAxis);
      for (int y = y0; y < y1; ++y)
      {
         for (int x = x0; x < x1; ++x)
         {
            Premultiplied& sum = _sums[(static_cast<size_t>(y - _y0) * static_cast<size_t>(_x1 - _x0)) + static_cast<size_t>(x - _x0)];
            for (int sy = 0; sy < samplesPerAxis; ++sy)
            {
               for (int sx = 0; sx < samplesPerAxis; ++sx)
               {
                  const Vec2 p{x + ((sx + 0.5) * step), y + ((sy + 0.5) * step)};
                  if (!edges[0].holds(p) || !edges[1].holds(p) || !edges[2].holds(p))
                  {
                     continue;
                  }
                  const Vec2 uv = canvasToImage.apply(p);
                  const Premultiplied sample = sampleBilinear(image, uv.x, uv.y);
                  sum.r += sample.r * share;
                  sum.g += sample.g * share;
                  sum.b += sample.b * share;
                  sum.a += sample.a * share;
               }
            }
         }
      }
   }

   // Lays the summed pixels over the canvas; where folded triangles overlap, at most fully.
   void composite(const PartLook& look, const std::vector<Vec2>& clip, int samplesPerAxis, Image& canvas) const
   {
      for (int y = _y0; y < _y1; ++y)
      {
         for (int x = _x0; x < _x1; ++x)
         {
            Premultiplied sum = _sums[(static_cast<size_t>(y - _y0) * static_cast<size_t>(_x1 - _x0)) + static_cast<size_t>(x - _x0)];
            if (sum.a > 1.0f)
            {
               sum = {sum.r / sum.a, sum.g / sum.a, sum.b / sum.a, 1.0f};
            }
            if (sum.a <= 0.0f)
            {
               continue;
            }
            layOn(canvas.at(x, y), scaled(sum, clipShare(clip, x, y, samplesPerAxis)), look);
         }
      }
   }

private:
   int _x0 = 0;
   int _y0 = 0;
   int _x1 = 0;
   int _y1 = 0;
   std::vector<Premultiplied> _sums;
};

// Draws a mesh: its picture over its triangles, wherever their points are on this pose.
void drawMesh(
   const Image& image,
   const MeshOnCanvas& placed,
   const PartLook& look,
   const std::vector<Vec2>& clip,
   int samplesPerAxis,
   Rows rows,
   Image& canvas
)
{
   const Mesh& mesh = placed.mesh;
   if (placed.points.empty())
   {
      return;
   }
   MeshCoverage coverage(boundsOf(placed.points), rows, canvas);
   for (size_t t = 0; (t + 2) < mesh.triangles.size(); t += 3)
   {
      std::array<Vec2, 3> corners;
      std::array<Vec2, 3> texels;
      for (size_t corner = 0; corner < 3; ++corner)
      {
         const int point = mesh.triangles[t + corner];
         corners[corner] = placed.points[point];
         texels[corner] = {mesh.uvs[point].x * image.width, mesh.uvs[point].y * image.height};
      }
      coverage.add(image, corners, texels, samplesPerAxis);
   }
   coverage.composite(look, clip, samplesPerAxis, canvas);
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

namespace
{
// Calls `draw(image, imageToCanvas, look, mesh, clip)` for each visible attachment, in draw order;
// `mesh` is null for a plain picture, `clip` the canvas outline of the mask on it (empty for none).
template <typename Draw>
void forEachDrawn(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   const ImageLookup& images,
   const RenderOptions& options,
   Draw draw
)
{
   const int slotCount = static_cast<int>(rig.slots.size());
   const DrawOrder order = completeDrawOrder(pose.drawOrder, slotCount);
   std::vector<std::vector<Vec2>> clips = clipOutlines(rig, pose, world, order);
   for (std::vector<Vec2>& clip : clips)
   {
      for (Vec2& p : clip)
      {
         p = options.view.apply(p);
      }
   }
   for (size_t i = 0; i < order.size(); ++i)
   {
      const int slot = order[i];
      const std::vector<Vec2>& clip = clips[i];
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
      const Image* image = images(poseImageOf(rig, pose, slot, options.skin, *attachment));
      if ((image == nullptr) || image->isEmpty())
      {
         continue;
      }
      const std::optional<Color> dark = (s < pose.darkColors.size()) ? pose.darkColors[s] : rig.slots[s].dark;
      const PartLook look{(s < pose.colors.size()) ? pose.colors[s] : Color{}, rig.slots[s].blend, dark};
      const Affine imageToCanvas = attachmentToCanvas(*attachment, *image, world.bones[rig.slots[s].bone], options.view);
      if (!attachment->mesh)
      {
         draw(*image, imageToCanvas, look, nullptr, clip);
         continue;
      }
      MeshOnCanvas placed{
         *attachment->mesh, meshWorldPoints(*attachment->mesh, world, poseDeformOf(rig, pose, slot, options.skin, *attachment))
      };
      for (Vec2& p : placed.points)
      {
         p = options.view.apply(p);
      }
      draw(*image, imageToCanvas, look, &placed, clip);
   }
}

// A visible attachment as it is laid on the canvas; `mesh` is empty for a plain picture.
struct DrawnPart
{
   const Image* image = nullptr;
   Affine imageToCanvas;
   PartLook look;
   std::optional<MeshOnCanvas> mesh;
   std::vector<Vec2> clip;  // the mask outline on the canvas; empty for none
};

// Below this many rows per band, starting a thread costs more than it saves.
constexpr int minimumBandRows = 32;
}  // namespace

void renderPose(
   const Rig& rig,
   const Pose& pose,
   const WorldPose& world,
   const ImageLookup& images,
   const RenderOptions& options,
   Image& canvas
)
{
   const int samplesPerAxis = std::max(1, options.samplesPerAxis);
   std::vector<DrawnPart> parts;
   forEachDrawn(
      rig,
      pose,
      world,
      images,
      options,
      [&parts](
         const Image& image, const Affine& imageToCanvas, const PartLook& look, const MeshOnCanvas* mesh, const std::vector<Vec2>& clip
      ) { parts.push_back({&image, imageToCanvas, look, (mesh != nullptr) ? std::optional<MeshOnCanvas>(*mesh) : std::nullopt, clip}); }
   );
   // Every pixel sees the same parts in the same order in whichever band it lies, so the bands
   // give exactly the picture one pass over the whole canvas gives.
   const auto drawBand = [&parts, &canvas, samplesPerAxis](Rows rows)
   {
      for (const DrawnPart& part : parts)
      {
         if (part.mesh)
         {
            drawMesh(*part.image, *part.mesh, part.look, part.clip, samplesPerAxis, rows, canvas);
            continue;
         }
         drawImage(*part.image, part.imageToCanvas, part.look, part.clip, samplesPerAxis, rows, canvas);
      }
   };
   const int bandCount =
      options.isSplitIntoBands
         ? std::clamp(canvas.height / minimumBandRows, 1, static_cast<int>(std::max(1u, std::thread::hardware_concurrency())))
         : 1;
   std::vector<std::future<void>> bands;
   for (int band = 1; band < bandCount; ++band)
   {
      const Rows rows{canvas.height * band / bandCount, canvas.height * (band + 1) / bandCount};
      bands.push_back(std::async(std::launch::async, drawBand, rows));
   }
   drawBand({0, canvas.height / bandCount});
   for (std::future<void>& band : bands)
   {
      band.get();
   }
}

CanvasBounds united(const CanvasBounds& l, const CanvasBounds& r)
{
   return {std::min(l.minX, r.minX), std::min(l.minY, r.minY), std::max(l.maxX, r.maxX), std::max(l.maxY, r.maxY)};
}

std::optional<CanvasBounds>
drawnBounds(const Rig& rig, const Pose& pose, const WorldPose& world, const ImageLookup& images, const RenderOptions& options)
{
   std::optional<CanvasBounds> bounds;
   forEachDrawn(
      rig,
      pose,
      world,
      images,
      options,
      [&bounds](const Image& image, const Affine& imageToCanvas, const PartLook&, const MeshOnCanvas* mesh, const std::vector<Vec2>& clip)
      {
         if ((mesh != nullptr) && mesh->points.empty())
         {
            return;
         }
         CanvasBounds b = (mesh != nullptr) ? boundsOf(mesh->points) : boundsOf(image, imageToCanvas);
         if (!clip.empty())
         {
            // A masked part shows only inside the mask.
            const CanvasBounds mask = boundsOf(clip);
            b = {std::max(b.minX, mask.minX), std::max(b.minY, mask.minY), std::min(b.maxX, mask.maxX), std::min(b.maxY, mask.maxY)};
            if ((b.minX > b.maxX) || (b.minY > b.maxY))
            {
               return;
            }
         }
         bounds = bounds ? united(*bounds, b) : b;
      }
   );
   return bounds;
}
