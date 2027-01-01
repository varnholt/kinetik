#include "exporters/web_page_data.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <tuple>

#include "core/mesh_binding.h"
#include "core/physics.h"
#include "core/rasterizer.h"
#include "exporters/texture_atlas.h"

namespace
{
using Json = nlohmann::ordered_json;

// Fine enough that the rounding never shows, coarse enough for short numbers.
constexpr double stepSize = 1.0 / 16.0;
constexpr double colorDigits = 1000.0;
// Wide enough that parts do not bleed into each other on the page's smaller copies of the texture.
constexpr int atlasPadding = 8;
// Every WebGL 2 device takes pages of this size.
constexpr int largestPage = 2048;
// A picture reaches this far into the empty pixels around it, so its edge fades out softly.
constexpr int softEdge = 1;

struct WholePoint
{
   int64_t x = 0;
   int64_t y = 0;
};

WholePoint inSteps(Vec2 p)
{
   return {std::llround(p.x / stepSize), std::llround(p.y / stepSize)};
}

double rounded(double value)
{
   return std::round(value * colorDigits) / colorDigits;
}

Json colorJson(const Color& color)
{
   return {rounded(color.r), rounded(color.g), rounded(color.b), rounded(color.a)};
}

Json darkJson(const Color& color)
{
   return {rounded(color.r), rounded(color.g), rounded(color.b)};
}

const char* playbackName(LoopMode mode)
{
   switch (mode)
   {
      case LoopMode::PingPong:
         return "pingpong";
      case LoopMode::Once:
         return "once";
      case LoopMode::Loop:
         break;
   }
   return "loop";
}

const char* blendName(BlendMode blend)
{
   switch (blend)
   {
      case BlendMode::Additive:
         return "add";
      case BlendMode::Multiply:
         return "multiply";
      case BlendMode::Screen:
         return "screen";
      case BlendMode::Normal:
         break;
   }
   return "normal";
}

// Each frame's visible parts of one animation in one skin.
using FrameParts = std::vector<std::vector<DrawnPart>>;

FrameParts partsOfFrames(const Project& project, const Animation& animation, int skin)
{
   const Rig& rig = project.spine.rig;
   RenderOptions options;
   options.view.d = -1;  // y down, at the art's own size
   options.hiddenSlot = project.markerSlot();
   options.skin = skin;
   const ImageLookup images = [&project](const std::string& name) { return project.image(name); };
   FrameParts frames;
   for (const Pose& pose : framePoses(rig, animation))
   {
      frames.push_back(drawnParts(rig, pose, solveWorld(rig, pose, skin), images, options));
   }
   return frames;
}

// The images the frames show, packed into texture pages.
class Pictures
{
public:
   Pictures(const Project& project, const std::vector<FrameParts>& allFrames)
   {
      std::map<std::string, const Image*> shown;
      for (const FrameParts& frames : allFrames)
      {
         for (const std::vector<DrawnPart>& parts : frames)
         {
            for (const DrawnPart& part : parts)
            {
               shown.emplace(part.imageName, part.image);
            }
         }
      }
      std::vector<NamedImage> images;
      for (const auto& [name, image] : shown)
      {
         images.push_back({name, image, !isMeshImage(project.spine.rig, name)});
      }
      AtlasSettings settings;
      settings.maxPageSize = largestPage;
      settings.padding = atlasPadding;
      _atlas = packAtlas(images, settings);
      for (const AtlasRegion& region : _atlas.regions)
      {
         _regions.emplace(region.name, &region);
      }
   }

   const AtlasRegion& region(const std::string& imageName) const
   {
      return *_regions.at(imageName);
   }

   Json pages() const
   {
      Json pages = Json::array();
      for (const Image& page : _atlas.pages)
      {
         pages.push_back("data:image/png;base64," + base64(pngBytes(page)));
      }
      return pages;
   }

private:
   TextureAtlas _atlas;
   std::map<std::string, const AtlasRegion*> _regions;
};

// The visible rectangle of a picture in image pixels, with its soft edge.
std::array<Vec2, 4> pictureCorners(const AtlasRegion& region)
{
   const double left = region.trimmedLeft - softEdge;
   const double top = region.originalHeight - region.trimmedBottom - region.height - softEdge;
   const double right = left + region.width + (2 * softEdge);
   const double bottom = top + region.height + (2 * softEdge);
   return {Vec2{left, top}, Vec2{right, top}, Vec2{right, bottom}, Vec2{left, bottom}};
}

// Where the pixel `p` of a part image lies in its page.
Vec2 onPage(const AtlasRegion& region, Vec2 p)
{
   const int trimmedTop = region.originalHeight - region.trimmedBottom - region.height;
   return {p.x - region.trimmedLeft + region.x, p.y - trimmedTop + region.y};
}

// Pictures cut into triangles; parts that show the same image on the same mesh share one.
class Shapes
{
public:
   explicit Shapes(const Pictures& pictures) : _pictures(pictures)
   {
   }

   int indexOf(const DrawnPart& part)
   {
      const auto [found, isNew] = _indices.try_emplace({part.imageName, part.mesh}, static_cast<int>(_list.size()));
      if (isNew)
      {
         _list.push_back(describe(part));
      }
      return found->second;
   }

   const Json& list() const
   {
      return _list;
   }

private:
   Json describe(const DrawnPart& part) const
   {
      const AtlasRegion& region = _pictures.region(part.imageName);
      Json uvs = Json::array();
      const auto add = [&uvs, &region](Vec2 imagePixel)
      {
         const Vec2 p = onPage(region, imagePixel);
         uvs.push_back(rounded(p.x));
         uvs.push_back(rounded(p.y));
      };
      if (part.mesh == nullptr)
      {
         for (const Vec2 corner : pictureCorners(region))
         {
            add(corner);
         }
         return {{"page", region.page}, {"uvs", uvs}, {"triangles", {0, 1, 2, 0, 2, 3}}};
      }
      for (const Vec2 uv : part.mesh->uvs)
      {
         add({uv.x * part.image->width, uv.y * part.image->height});
      }
      return {{"page", region.page}, {"uvs", uvs}, {"triangles", part.mesh->triangles}};
   }

   const Pictures& _pictures;
   std::map<std::pair<std::string, const Mesh*>, int> _indices;
   Json _list = Json::array();
};

// The points of every track, written once however many skins move alike.
class PointStream
{
public:
   // Appends the points of a track, frame by frame, and returns where they start.
   size_t add(const std::vector<std::vector<WholePoint>>& frames)
   {
      std::string bytes;
      for (size_t frame = 0; frame < frames.size(); ++frame)
      {
         WholePoint before;
         for (size_t i = 0; i < frames[frame].size(); ++i)
         {
            const WholePoint& p = frames[frame][i];
            const WholePoint& reference = (frame > 0) ? frames[frame - 1][i] : before;
            append(bytes, p.x - reference.x);
            append(bytes, p.y - reference.y);
            before = p;
         }
      }
      const auto [found, isNew] = _starts.try_emplace(bytes, _bytes.size());
      if (isNew)
      {
         _bytes += bytes;
      }
      return found->second;
   }

   const std::string& bytes() const
   {
      return _bytes;
   }

private:
   static void append(std::string& bytes, int64_t difference)
   {
      constexpr uint64_t sevenBits = 0x7f;
      constexpr uint64_t moreFollows = 0x80;
      uint64_t zigzag = (difference < 0) ? ((static_cast<uint64_t>(-(difference + 1)) * 2) + 1) : (static_cast<uint64_t>(difference) * 2);
      while (zigzag > sevenBits)
      {
         bytes += static_cast<char>((zigzag & sevenBits) | moreFollows);
         zigzag >>= 7;
      }
      bytes += static_cast<char>(zigzag);
   }

   std::string _bytes;
   std::map<std::string, size_t> _starts;
};

// One part (or mask) through an animation.
struct Track
{
   std::optional<int> shape;  // none for a mask
   BlendMode blend = BlendMode::Normal;
   std::vector<int> shownFrames;
   std::vector<std::vector<WholePoint>> points;
   std::vector<Color> colors;
   std::vector<std::optional<Color>> darks;
};

// A list with one entry per shown frame, or a single entry when all are alike.
template <typename Value, typename ToJson>
Json perFrame(const std::vector<Value>& values, ToJson toJson)
{
   const bool isSteady = std::ranges::all_of(values, [&values](const Value& value) { return value == values.front(); });
   Json list = Json::array();
   for (size_t i = 0; i < (isSteady ? 1 : values.size()); ++i)
   {
      list.push_back(toJson(values[i]));
   }
   return list;
}

Json frameRuns(const std::vector<int>& frames)
{
   std::vector<int> runs;
   for (const int frame : frames)
   {
      if (!runs.empty() && (frame == (runs[runs.size() - 2] + runs.back())))
      {
         ++runs.back();
         continue;
      }
      runs.push_back(frame);
      runs.push_back(1);
   }
   return runs;
}

// Turns the frames of one animation in one skin into tracks and draw lists.
class LookBuilder
{
public:
   LookBuilder(const Pictures& pictures, Shapes& shapes, PointStream& points) : _pictures(pictures), _shapes(shapes), _points(points)
   {
   }

   Json build(const FrameParts& frames)
   {
      for (size_t frame = 0; frame < frames.size(); ++frame)
      {
         addFrame(static_cast<int>(frame), frames[frame]);
      }
      Json tracks = Json::array();
      for (const Track& track : _tracks)
      {
         tracks.push_back(trackJson(track));
      }
      return {{"tracks", tracks}, {"lists", _lists}, {"order", _order}};
   }

private:
   // What makes two parts of different frames the same track; a mask has no shape.
   using TrackKey = std::tuple<int, std::optional<int>, size_t>;

   void addFrame(int frame, const std::vector<DrawnPart>& parts)
   {
      std::vector<int> list;
      std::vector<Vec2> mask;
      int maskCount = 0;
      for (const DrawnPart& part : parts)
      {
         if (part.clip != mask)
         {
            if (!mask.empty())
            {
               list.push_back(webMaskEnd);
            }
            mask = part.clip;
            if (!mask.empty())
            {
               list.push_back(webMaskStart - addMask(frame, maskCount, mask));
               ++maskCount;
            }
         }
         list.push_back(addPart(frame, part));
      }
      if (!mask.empty())
      {
         list.push_back(webMaskEnd);
      }
      const auto [found, isNew] = _listIndices.try_emplace(list, static_cast<int>(_lists.size()));
      if (isNew)
      {
         _lists.push_back(list);
      }
      _order.push_back(found->second);
   }

   int addMask(int frame, int place, const std::vector<Vec2>& outline)
   {
      const int index = trackOf({place, std::nullopt, outline.size()});
      Track& track = _tracks[index];
      track.shownFrames.push_back(frame);
      std::vector<WholePoint>& points = track.points.emplace_back();
      std::ranges::transform(outline, std::back_inserter(points), inSteps);
      return index;
   }

   int addPart(int frame, const DrawnPart& part)
   {
      const int shape = _shapes.indexOf(part);
      const size_t pointCount = (part.mesh != nullptr) ? part.meshPoints.size() : 4;
      const int index = trackOf({part.slot, shape, pointCount});
      Track& track = _tracks[index];
      track.shape = shape;
      track.blend = part.look.blend;
      track.shownFrames.push_back(frame);
      track.colors.push_back(part.look.color);
      track.darks.push_back(part.look.dark);
      std::vector<WholePoint>& points = track.points.emplace_back();
      if (part.mesh != nullptr)
      {
         std::ranges::transform(part.meshPoints, std::back_inserter(points), inSteps);
      }
      else
      {
         for (const Vec2 corner : pictureCorners(_pictures.region(part.imageName)))
         {
            points.push_back(inSteps(part.imageToCanvas.apply(corner)));
         }
      }
      return index;
   }

   int trackOf(const TrackKey& key)
   {
      const auto [found, isNew] = _trackIndices.try_emplace(key, static_cast<int>(_tracks.size()));
      if (isNew)
      {
         _tracks.emplace_back();
      }
      return found->second;
   }

   Json trackJson(const Track& track)
   {
      Json json;
      if (track.shape)
      {
         json["shape"] = *track.shape;
      }
      json["count"] = track.points.front().size();
      json["shown"] = frameRuns(track.shownFrames);
      json["at"] = _points.add(track.points);
      if (track.blend != BlendMode::Normal)
      {
         json["blend"] = blendName(track.blend);
      }
      if (!std::ranges::all_of(track.colors, &Color::isWhite))
      {
         json["colors"] = perFrame(track.colors, colorJson);
      }
      if (std::ranges::any_of(track.darks, [](const auto& dark) { return dark.has_value(); }))
      {
         // Without tint black the shadows stay black.
         json["darks"] = perFrame(track.darks, [](const std::optional<Color>& dark) { return darkJson(dark.value_or(Color{0, 0, 0})); });
      }
      return json;
   }

   const Pictures& _pictures;
   Shapes& _shapes;
   PointStream& _points;
   std::vector<Track> _tracks;
   std::map<TrackKey, int> _trackIndices;
   std::vector<std::vector<int>> _lists;
   std::map<std::vector<int>, int> _listIndices;
   std::vector<int> _order;
};

bool showsAnything(const std::vector<FrameParts>& animations)
{
   return std::ranges::any_of(
      animations, [](const FrameParts& frames) { return std::ranges::any_of(frames, [](const auto& parts) { return !parts.empty(); }); }
   );
}
}  // namespace

std::string base64(const std::string& bytes)
{
   constexpr const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   std::string text;
   text.reserve(((bytes.size() + 2) / 3) * 4);
   for (size_t i = 0; i < bytes.size(); i += 3)
   {
      const size_t count = std::min<size_t>(3, bytes.size() - i);
      uint32_t bits = 0;
      for (size_t b = 0; b < 3; ++b)
      {
         bits = (bits << 8) | ((b < count) ? static_cast<uint8_t>(bytes[i + b]) : 0U);
      }
      for (size_t digit = 0; digit < 4; ++digit)
      {
         text += (digit <= count) ? digits[(bits >> (18 - (6 * digit))) & 0x3f] : '=';
      }
   }
   return text;
}

Json webPageData(const Project& project, const std::vector<const Animation*>& animations, int shownSkin)
{
   const Rig& rig = project.spine.rig;
   std::vector<FrameParts> allFrames;  // the animations of the first skin, then of the next
   Json skinNames = Json::array();
   int shownIndex = 0;
   for (int skin = defaultSkin; skin < static_cast<int>(rig.skins.size()); ++skin)
   {
      std::vector<FrameParts> frames;
      for (const Animation* animation : animations)
      {
         frames.push_back(partsOfFrames(project, *animation, skin));
      }
      if (!showsAnything(frames))
      {
         continue;
      }
      if (skin == shownSkin)
      {
         shownIndex = static_cast<int>(skinNames.size());
      }
      skinNames.push_back(rig.skinName(skin));
      std::ranges::move(frames, std::back_inserter(allFrames));
   }

   const Pictures pictures(project, allFrames);
   Shapes shapes(pictures);
   PointStream points;
   Json animationList = Json::array();
   for (size_t a = 0; a < animations.size(); ++a)
   {
      Json looks = Json::array();
      for (size_t skin = 0; skin < skinNames.size(); ++skin)
      {
         looks.push_back(LookBuilder(pictures, shapes, points).build(allFrames[(skin * animations.size()) + a]));
      }
      const Animation& animation = *animations[a];
      animationList.push_back(
         {{"name", animation.name},
          {"ms", animation.frameMilliseconds},
          {"playback", playbackName(animation.loopMode)},
          {"frames", animation.frameCount},
          {"looks", looks}}
      );
   }
   return {
      {"skins", skinNames},
      {"skin", shownIndex},
      {"step", stepSize},
      {"pages", pictures.pages()},
      {"shapes", shapes.list()},
      {"animations", animationList},
      {"points", base64(points.bytes())},
   };
}
