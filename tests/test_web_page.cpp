// Tests for the web page export: what the page's player is given must be what Kinetik draws.

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "core/physics.h"
#include "core/project.h"
#include "core/rasterizer.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/web_page_data.h"
#include "exporters/web_page_exporter.h"

namespace
{
using Json = nlohmann::ordered_json;

std::string bytesOf(const std::string& base64Text)
{
   const std::string digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   std::string bytes;
   unsigned bits = 0;
   int bitCount = 0;
   for (const char c : base64Text)
   {
      if (c == '=')
      {
         break;
      }
      bits = (bits << 6) | static_cast<unsigned>(digits.find(c));
      bitCount += 6;
      if (bitCount >= 8)
      {
         bitCount -= 8;
         bytes += static_cast<char>((bits >> bitCount) & 0xff);
      }
   }
   return bytes;
}

// A track's points on each frame that shows it, read as the page reads them.
std::map<int, std::vector<Vec2>> pointsByFrame(const Json& data, const std::string& packed, const Json& track)
{
   size_t at = track["at"].get<size_t>();
   const auto nextDifference = [&packed, &at]
   {
      long long zigzag = 0;
      int shift = 0;
      unsigned char byte = 0;
      do
      {
         byte = static_cast<unsigned char>(packed.at(at++));
         zigzag |= static_cast<long long>(byte & 0x7f) << shift;
         shift += 7;
      } while ((byte & 0x80) != 0);
      return ((zigzag % 2) != 0) ? (-(zigzag + 1) / 2) : (zigzag / 2);
   };
   const double step = data["step"].get<double>();
   const size_t count = track["count"].get<size_t>();
   std::map<int, std::vector<Vec2>> frames;
   std::vector<Vec2> before;
   for (size_t run = 0; run < track["shown"].size(); run += 2)
   {
      for (int i = 0; i < track["shown"][run + 1].get<int>(); ++i)
      {
         std::vector<Vec2> points;
         for (size_t p = 0; p < count; ++p)
         {
            const Vec2 reference = !before.empty() ? before[p] : (points.empty() ? Vec2{} : points.back());
            const double x = reference.x + static_cast<double>(nextDifference());
            const double y = reference.y + static_cast<double>(nextDifference());
            points.push_back({x, y});
         }
         before = points;
         for (Vec2& point : points)
         {
            point = point * step;
         }
         frames.emplace(track["shown"][run].get<int>() + i, points);
      }
   }
   return frames;
}

// Compares every frame of every animation of `project`, in one skin of the page, with what Kinetik draws.
struct Comparison
{
   bool sameParts = true;
   bool sameMasks = true;
   bool sameColors = true;
   double largestError = 0;  // art pixels
};

double distance(Vec2 a, Vec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

// The rounding of two corners, in pixels of a picture that may be drawn smaller than it is.
constexpr double pictureTolerance = 0.5;

// Whether `track` has `color` on the shown frame number `shown`.
bool isColor(const Json& track, size_t shown, const Color& color)
{
   if (!track.contains("colors"))
   {
      return color.isWhite();
   }
   const Json& list = track["colors"];
   const Json& entry = list[(list.size() == 1) ? 0 : shown];
   constexpr double tolerance = 0.001;
   return (std::abs(entry[0].get<double>() - color.r) < tolerance) && (std::abs(entry[1].get<double>() - color.g) < tolerance) &&
          (std::abs(entry[2].get<double>() - color.b) < tolerance) && (std::abs(entry[3].get<double>() - color.a) < tolerance);
}

Comparison compare(const Project& project, const Json& data, int skin, size_t look)
{
   Comparison result;
   const std::string packed = bytesOf(data["points"].get<std::string>());
   RenderOptions options;
   options.view.d = -1;
   options.skin = skin;
   options.hiddenSlot = project.markerSlot();
   const Rig& rig = project.spine.rig;
   for (size_t a = 0; a < project.spine.animations.size(); ++a)
   {
      const Json& shown = data["animations"][a]["looks"][look];
      std::vector<std::map<int, std::vector<Vec2>>> tracks;
      for (const Json& track : shown["tracks"])
      {
         tracks.push_back(pointsByFrame(data, packed, track));
      }
      const std::vector<Pose> poses = framePoses(rig, project.spine.animations[a]);
      for (int frame = 0; frame < static_cast<int>(poses.size()); ++frame)
      {
         const auto parts = drawnParts(
            rig,
            poses[frame],
            solveWorld(rig, poses[frame], skin),
            [&project](const std::string& name) { return project.image(name); },
            options
         );
         size_t next = 0;
         std::vector<Vec2> mask;
         for (const Json& entryJson : shown["lists"][shown["order"][frame].get<size_t>()])
         {
            const int entry = entryJson.get<int>();
            if (entry < 0)
            {
               mask = (entry == webMaskEnd) ? std::vector<Vec2>{} : tracks[webMaskStart - entry].at(frame);
               continue;
            }
            if (next >= parts.size())
            {
               result.sameParts = false;
               break;
            }
            const DrawnPart& part = parts[next++];
            const Json& track = shown["tracks"][entry];
            const std::vector<Vec2>& points = tracks[entry].at(frame);
            result.sameMasks = result.sameMasks && (mask.size() == part.clip.size());
            for (size_t i = 0; (i < mask.size()) && result.sameMasks; ++i)
            {
               result.largestError = std::max(result.largestError, distance(mask[i], part.clip[i]));
            }
            const auto shownBefore = static_cast<size_t>(std::distance(tracks[entry].begin(), tracks[entry].find(frame)));
            result.sameColors = result.sameColors && isColor(track, shownBefore, part.look.color);
            if (part.mesh != nullptr)
            {
               result.sameParts = result.sameParts && (points.size() == part.meshPoints.size());
               for (size_t i = 0; (i < points.size()) && result.sameParts; ++i)
               {
                  result.largestError = std::max(result.largestError, distance(points[i], part.meshPoints[i]));
               }
               continue;
            }
            // The rectangle is cut to what is visible. Its corners must be as far apart on the
            // picture as on the texture page, or the picture would be stretched or turned.
            result.sameParts = result.sameParts && (points.size() == 4);
            const Affine toImage = part.imageToCanvas.inverse();
            const Json& uvs = data["shapes"][track["shape"].get<size_t>()]["uvs"];
            const auto onPage = [&uvs](size_t i) { return Vec2{uvs[i * 2].get<double>(), uvs[(i * 2) + 1].get<double>()}; };
            for (size_t i = 1; (i < points.size()) && result.sameParts; ++i)
            {
               const Vec2 across = toImage.apply(points[i]) - toImage.apply(points[0]);
               result.sameParts = distance(across, onPage(i) - onPage(0)) < pictureTolerance;
            }
         }
         result.sameParts = result.sameParts && (next == parts.size());
      }
   }
   return result;
}

std::vector<const Animation*> allAnimations(const Project& project)
{
   std::vector<const Animation*> animations;
   for (const Animation& animation : project.spine.animations)
   {
      animations.push_back(&animation);
   }
   return animations;
}

void testExamplesPlayAlike(const Check& check)
{
   constexpr double roundingError = 0.05;  // half a step on both axes
   for (const std::string file : {"ninja/spine/ninja.kinetik.json", "boss/spine/boss.kinetik.json"})
   {
      const auto project = Project::open(std::filesystem::path(EXAMPLES_FOLDER) / file);
      check(project.has_value(), "the example opens for the web page: " + file);
      if (!project)
      {
         continue;
      }
      const Json data = webPageData(*project, allAnimations(*project), defaultSkin);
      check(data["skins"].size() == (project->spine.rig.skins.size() + 1), "the page offers every skin of " + file);
      for (size_t look = 0; look < data["skins"].size(); ++look)
      {
         const Comparison found = compare(*project, data, static_cast<int>(look) + defaultSkin, look);
         const std::string where = " in the page as in Kinetik: " + file + ", skin " + data["skins"][look].get<std::string>();
         check(found.sameParts, "every frame draws the same parts in the same order" + where);
         check(found.sameColors, "every frame has the same colours" + where);
         check(found.largestError < roundingError, "every mesh point is at the same place" + where);
      }
   }
}

// Masks, colours, tint black and blend modes reach the page.
void testLooksReachThePage(const Check& check)
{
   auto project = Project::open(EXAMPLE_PROJECT_FILE);
   check(project.has_value(), "the example opens for the page's looks");
   if (!project)
   {
      return;
   }
   Rig& rig = project->spine.rig;
   const Pose pose = framePose(rig, project->spine.animations[0], 0);
   const int lastSlot =
      drawnParts(rig, pose, solveWorld(rig, pose), [&project](const std::string& name) { return project->image(name); }, {}).back().slot;
   rig.slots[lastSlot].blend = BlendMode::Additive;
   rig.slots[lastSlot].dark = Color{0.2, 0, 0};
   rig.slots[lastSlot].color = Color{1, 0.5, 0.25, 0.75};
   ClippingAttachment mask;
   mask.name = "window";
   mask.endSlot = lastSlot;
   for (const Vec2 corner : {Vec2{-90, 0}, Vec2{90, 0}, Vec2{0, 300}})
   {
      mask.points.push_back({BoneInfluence{.bone = 0, .position = corner, .weight = 1}});
   }
   rig.slots[0].clippings.push_back(mask);
   rig.slots[0].setupAttachment = "window";
   project->spine.animations.resize(1);
   project->spine.animations[0].attachments.erase(0);

   const Json data = webPageData(*project, allAnimations(*project), defaultSkin);
   const Comparison found = compare(*project, data, defaultSkin, 0);
   const Json& look = data["animations"][0]["looks"][0];
   const bool hasMask = std::ranges::any_of(look["lists"][0], [](const Json& entry) { return entry.get<int>() <= webMaskStart; });
   check(hasMask && found.sameMasks && (found.largestError < 0.05), "a mask cuts the same parts at the same place in the page");
   const auto special = std::ranges::find_if(look["tracks"], [](const Json& track) { return track.value("blend", "") == "add"; });
   check(special != look["tracks"].end(), "a part's blend mode reaches the page");
   if (special != look["tracks"].end())
   {
      check((*special)["colors"][0] == Json({1.0, 0.5, 0.25, 0.75}), "a part's colour reaches the page");
      check((*special)["darks"][0] == Json({0.2, 0.0, 0.0}), "a part's tint black reaches the page");
   }
}

void testPageFile(const Check& check)
{
   auto project = Project::open(EXAMPLE_PROJECT_FILE);
   check(project.has_value(), "the example opens for the page file");
   if (!project)
   {
      return;
   }
   const auto folder = emptyTestFolder("web_page");
   ExportSettings& exports = project->settings.exports;
   check(!chooseOnlyFormats(exports, {"web"}).has_value(), "the web page is an export format");
   exports.folder = folder.string();
   exports.everySkin = true;
   project->spine.animations.resize(1);
   project->spine.animations[0].name = "</script><b>wave";
   const ExportReport report = exportAnimations(*project, allAnimations(*project), skinsToExport(*project, defaultSkin));
   check(report.errors.empty() && (report.written.size() == 1), "the page is one file, also with every skin exported");
   std::ifstream in(folder / "ninja.html", std::ios::binary);
   const std::string page((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   check(!page.empty() && (page.find("@KINETIK_DATA@") == std::string::npos), "the character is in the page");
   check(page.find("</script><b>") == std::string::npos, "a name with markup in it stays a name");
   check(
      (page.find("http://") == std::string::npos) && (page.find("https://") == std::string::npos), "the page loads nothing from elsewhere"
   );

   project->spine.animations.clear();
   check(webPageData(*project, {}, defaultSkin)["animations"].empty(), "a character without animations still gives a page");
}
}  // namespace

void testWebPage(const Check& check)
{
   testExamplesPlayAlike(check);
   testLooksReachThePage(check);
   testPageFile(check);
}
