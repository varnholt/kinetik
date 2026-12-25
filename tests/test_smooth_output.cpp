// Tests for the smooth output: texture atlases for game runtimes, smooth PNG sequences and
// videos, and smooth rendering next to the pixel art path.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/physics.h"
#include "core/project.h"
#include "core/smooth_frames.h"
#include "exporters/animated_png.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/spine_runtime_exporter.h"
#include "exporters/texture_atlas.h"
#include "exporters/video_export.h"
#include "io/spine_json.h"
#include "pixel/frame_renderer.h"

namespace
{
// A region as a Spine runtime reads it from the .atlas text.
struct ParsedRegion
{
   std::string page;
   std::vector<int> bounds;
   std::vector<int> offsets;
   int rotate = 0;
};

struct ParsedAtlas
{
   std::map<std::string, std::vector<int>> pageSizes;
   std::map<std::string, ParsedRegion> regions;
};

std::vector<int> numbersOf(const std::string& text)
{
   std::vector<int> numbers;
   std::stringstream stream(text);
   std::string number;
   while (std::getline(stream, number, ','))
   {
      numbers.push_back(std::stoi(number));
   }
   return numbers;
}

// Reads Spine's atlas format as the runtimes do: a page name after a blank line (or at the
// start), `key:value` lines, and a region name for every other line without a colon.
ParsedAtlas parseAtlas(const std::string& text)
{
   ParsedAtlas atlas;
   std::stringstream lines(text);
   std::string line;
   std::string page;
   ParsedRegion* region = nullptr;
   bool isPageNext = true;
   while (std::getline(lines, line))
   {
      if (line.empty())
      {
         isPageNext = true;
         continue;
      }
      const size_t colon = line.find(':');
      if (colon == std::string::npos)
      {
         if (isPageNext)
         {
            page = line;
            region = nullptr;
            isPageNext = false;
         }
         else
         {
            region = &atlas.regions[line];
            region->page = page;
         }
         continue;
      }
      const std::string key = line.substr(0, colon);
      const std::string value = line.substr(colon + 1);
      if (region == nullptr)
      {
         if (key == "size")
         {
            atlas.pageSizes[page] = numbersOf(value);
         }
         continue;
      }
      if (key == "bounds")
      {
         region->bounds = numbersOf(value);
      }
      else if (key == "offsets")
      {
         region->offsets = numbersOf(value);
      }
      else if (key == "rotate")
      {
         region->rotate = std::stoi(value);
      }
   }
   return atlas;
}

Image filled(int width, int height, Rgba color)
{
   Image image(width, height);
   image.clear(color);
   return image;
}

// An image with a transparent border around a pattern, so trimming and turning both show.
Image framedPattern(int width, int height, int border, uint8_t seed)
{
   Image image(width, height);
   for (int y = border; y < height - border; ++y)
   {
      for (int x = border; x < width - border; ++x)
      {
         image.at(x, y) = {static_cast<uint8_t>(seed + x * 7), static_cast<uint8_t>(y * 11), static_cast<uint8_t>(x * y), 255};
      }
   }
   return image;
}

// The pixel the region shows at (x, y) of its trimmed image, read from its page.
Rgba regionPixel(const TextureAtlas& atlas, const AtlasRegion& region, int x, int y)
{
   const Image& page = atlas.pages[region.page];
   // Stored a quarter turn counter-clockwise: image (x, y) sits at page (y, width - 1 - x).
   return region.isRotated ? page.at(region.x + y, region.y + (region.width - 1 - x)) : page.at(region.x + x, region.y + y);
}

// Equal, or both fully transparent: the colour of an invisible pixel is free (the atlas spreads
// colour into them against dark fringes).
bool isSameLook(const Rgba& l, const Rgba& r)
{
   return (l == r) || ((l.a == 0) && (r.a == 0));
}

bool isPowerOfTwo(int value)
{
   return (value > 0) && ((value & (value - 1)) == 0);
}

void checkAtlas(const Check& check, const std::vector<NamedImage>& images, const AtlasSettings& settings, const std::string& what)
{
   const TextureAtlas atlas = packAtlas(images, settings);
   check(atlas.regions.size() == images.size(), what + ": every part is in the atlas");
   bool isEveryPartOnce = true;
   for (const NamedImage& named : images)
   {
      isEveryPartOnce = isEveryPartOnce && (std::ranges::count(atlas.regions, named.name, &AtlasRegion::name) == 1);
   }
   check(isEveryPartOnce, what + ": each part once");

   bool isInside = true;
   bool isApart = true;
   bool isPixelPerfect = true;
   for (size_t i = 0; i < atlas.regions.size(); ++i)
   {
      const AtlasRegion& r = atlas.regions[i];
      const Image& page = atlas.pages[r.page];
      isInside = isInside && (r.x >= settings.padding) && (r.y >= settings.padding) &&
                 (r.x + r.pageWidth() + settings.padding <= page.width) && (r.y + r.pageHeight() + settings.padding <= page.height);
      for (size_t j = i + 1; j < atlas.regions.size(); ++j)
      {
         const AtlasRegion& o = atlas.regions[j];
         // Apart by at least the padding.
         const bool overlaps = (r.page == o.page) && (r.x < o.x + o.pageWidth() + settings.padding) &&
                               (o.x < r.x + r.pageWidth() + settings.padding) && (r.y < o.y + o.pageHeight() + settings.padding) &&
                               (o.y < r.y + r.pageHeight() + settings.padding);
         isApart = isApart && !overlaps;
      }
      const Image& source = *std::ranges::find(images, r.name, &NamedImage::name)->image;
      const int top = r.originalHeight - r.trimmedBottom - r.height;
      for (int y = 0; (y < r.height) && isPixelPerfect; ++y)
      {
         for (int x = 0; x < r.width; ++x)
         {
            isPixelPerfect = isPixelPerfect && isSameLook(regionPixel(atlas, r, x, y), source.at(r.trimmedLeft + x, top + y));
         }
      }
   }
   check(isInside, what + ": every part lies inside its page, padding included");
   check(isApart, what + ": no two parts overlap, nor touch their padding");
   check(isPixelPerfect, what + ": every part's pixels are copied unchanged");

   std::vector<std::string> pageFiles;
   for (size_t page = 0; page < atlas.pages.size(); ++page)
   {
      pageFiles.push_back("page" + std::to_string(page) + ".png");
      const Image& image = atlas.pages[page];
      const bool isOversized = (image.width > settings.maxPageSize) || (image.height > settings.maxPageSize);
      check(!isOversized, what + ": pages stay within the largest page size");
      if (settings.powerOfTwo)
      {
         check(isPowerOfTwo(image.width) && isPowerOfTwo(image.height), what + ": page sides are powers of two");
      }
   }

   const ParsedAtlas parsed = parseAtlas(atlasText(atlas, pageFiles));
   bool isReadBack = (parsed.regions.size() == atlas.regions.size()) && (parsed.pageSizes.size() == atlas.pages.size());
   for (const AtlasRegion& r : atlas.regions)
   {
      const auto it = parsed.regions.find(r.name);
      if (it == parsed.regions.end())
      {
         isReadBack = false;
         continue;
      }
      const ParsedRegion& p = it->second;
      const std::vector<int> offsets =
         p.offsets.empty() ? std::vector<int>{0, 0, r.width, r.height} : p.offsets;  // Spine's default: untrimmed
      isReadBack = isReadBack && (p.page == pageFiles[r.page]) && (p.bounds == std::vector<int>{r.x, r.y, r.width, r.height}) &&
                   (offsets == std::vector<int>{r.trimmedLeft, r.trimmedBottom, r.originalWidth, r.originalHeight}) &&
                   (p.rotate == (r.isRotated ? 90 : 0));
      const std::vector<int>& size = parsed.pageSizes.at(p.page);
      isReadBack = isReadBack && (size == std::vector<int>{atlas.pages[r.page].width, atlas.pages[r.page].height});
   }
   check(isReadBack, what + ": the .atlas text reads back as Spine's format, region for region");
}

void testAtlasPacking(const Check& check)
{
   std::vector<Image> pictures;
   pictures.push_back(framedPattern(40, 12, 3, 10));  // wide: may turn
   pictures.push_back(framedPattern(12, 40, 0, 20));  // untrimmed
   pictures.push_back(framedPattern(30, 30, 5, 30));
   pictures.push_back(Image(9, 9));  // fully transparent
   pictures.push_back(filled(1, 1, {255, 0, 0, 255}));
   for (int i = 0; i < 24; ++i)
   {
      pictures.push_back(framedPattern(8 + (i * 5) % 23, 6 + (i * 7) % 19, i % 3, static_cast<uint8_t>(i * 9)));
   }
   std::vector<std::string> names;
   for (size_t i = 0; i < pictures.size(); ++i)
   {
      names.push_back("parts/part_" + std::to_string(i));
   }
   std::vector<NamedImage> images;
   for (size_t i = 0; i < pictures.size(); ++i)
   {
      images.push_back({names[i], &pictures[i]});
   }

   checkAtlas(check, images, AtlasSettings{}, "default atlas");
   checkAtlas(
      check, images, AtlasSettings{.padding = 1, .maxPageSize = 64, .powerOfTwo = true, .rotate = true, .trim = true}, "small pages"
   );
   checkAtlas(
      check, images, AtlasSettings{.padding = 0, .maxPageSize = 100, .powerOfTwo = false, .rotate = false, .trim = false}, "untrimmed"
   );

   const TextureAtlas small = packAtlas(images, AtlasSettings{.padding = 1, .maxPageSize = 64, .powerOfTwo = true, .rotate = true});
   check(small.pages.size() > 1, "parts that do not fit one page go onto more pages");
   const TextureAtlas packed = packAtlas(images, AtlasSettings{});
   check(packed.pages.size() == 1, "parts that fit one page share it");
   const auto trimmed = std::ranges::find(packed.regions, names[0], &AtlasRegion::name);
   check(
      (trimmed->width == 34) && (trimmed->height == 6) && (trimmed->trimmedLeft == 3) && (trimmed->trimmedBottom == 3),
      "trimming cuts transparent borders and remembers them"
   );
}

void testAnimatedPng(const Check& check)
{
   const auto path = testTempRoot() / "smooth" / "three.png";
   std::filesystem::remove(path);
   const std::vector<Image> frames{filled(8, 6, {255, 0, 0, 255}), filled(8, 6, {0, 255, 0, 128}), filled(8, 6, {0, 0, 255, 0})};
   check(saveAnimatedPng(path, frames, 100), "an animated PNG is written");
   std::ifstream in(path, std::ios::binary);
   const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const size_t control = bytes.find("acTL");
   const bool hasThreeFrames = (control != std::string::npos) && (control + 8 <= bytes.size()) &&
                               (static_cast<size_t>(static_cast<unsigned char>(bytes[control + 7])) == frames.size());
   int frameControls = 0;
   for (size_t at = bytes.find("fcTL"); at != std::string::npos; at = bytes.find("fcTL", at + 1))
   {
      ++frameControls;
   }
   check(hasThreeFrames && (frameControls == 3), "an animated PNG holds every frame");
   const auto still = loadPng(path);
   check(still && (still->pixels == frames[0].pixels), "programs without animation show the first frame");
}

// A project with one part on a turned bone, so its edges run at a slant, and a swinging animation.
std::optional<Project> makeSwingProject(const std::filesystem::path& folder)
{
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder / "parts");
   savePng(filled(64, 32, {200, 60, 40, 255}), folder / "parts" / "plank.png");
   savePng(filled(16, 16, {40, 200, 60, 255}), folder / "parts" / "plank_green.png");
   std::ofstream(folder / "rig.json") << R"({
      "skeleton": {"images": "./parts/"},
      "bones": [{"name": "root"}, {"name": "arm", "parent": "root", "y": 40, "rotation": 30}],
      "slots": [{"name": "plank", "bone": "arm", "attachment": "plank"}],
      "skins": [{"name": "default", "attachments": {"plank": {"plank": {"x": 20, "width": 64, "height": 32}}}},
                {"name": "green", "attachments": {"plank": {"plank": {"path": "plank_green", "x": 20, "width": 64, "height": 32}}}}],
      "animations": {"swing": {"bones": {"arm": {"rotate": [{"time": 0, "value": 0}, {"time": 0.2, "value": 40}]}}}}
   })";
   auto project = Project::open(folder / "rig.json");
   if (!project)
   {
      return std::nullopt;
   }
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project->settings.exports, false);
   }
   return std::move(*project);
}

// The centre of what is drawn, weighted by coverage.
std::pair<double, double> coverageCentre(const Image& image, double& coverage)
{
   double x = 0;
   double y = 0;
   coverage = 0;
   for (int py = 0; py < image.height; ++py)
   {
      for (int px = 0; px < image.width; ++px)
      {
         const double a = image.at(px, py).a / 255.0;
         coverage += a;
         x += a * (px + 0.5);
         y += a * (py + 0.5);
      }
   }
   return (coverage > 0) ? std::pair{x / coverage, y / coverage} : std::pair{0.0, 0.0};
}

int softEdgePixels(const Image& image)
{
   return static_cast<int>(std::ranges::count_if(image.pixels, [](const Rgba& p) { return (p.a > 0) && (p.a < 255); }));
}

void testSmoothRender(const Check& check)
{
   auto project = makeSwingProject(testTempRoot() / "smooth_render");
   check(project.has_value(), "a project for smooth rendering opens");
   if (!project)
   {
      return;
   }
   const Animation& swing = project->spine.animations[0];
   const Pose pose = samplePose(project->spine.rig, swing, 2);
   const CellLayout cell = project->cellOf(&swing);
   const Image large = renderLarge(*project, pose, cell, defaultSkin);
   const SmoothFraming sameCanvas{project->canvasView(cell), large.width, large.height};
   const Image smooth = renderSmooth(*project, pose, sameCanvas, defaultSkin);
   double largeCoverage = 0;
   double smoothCoverage = 0;
   const auto [largeX, largeY] = coverageCentre(large, largeCoverage);
   const auto [smoothX, smoothY] = coverageCentre(smooth, smoothCoverage);
   check(largeCoverage > 0, "the pixel art path draws the part");
   check(
      (std::abs(largeX - smoothX) < 0.5) && (std::abs(largeY - smoothY) < 0.5) &&
         (std::abs(largeCoverage - smoothCoverage) < 0.02 * largeCoverage),
      "the smooth render shows the same pose in the same place as the pixel art path"
   );
   check(smooth.pixels != large.pixels, "the smooth render differs from the pixel art path");
   check(softEdgePixels(smooth) > softEdgePixels(large), "the smooth render softens the slanted edges");

   const Image sprite = renderSprite(*project, pose, cell, defaultSkin);
   check(
      (sprite.width != smooth.width) && (sprite.width * project->settings.pixel.scale == smooth.width),
      "the pixel art path shrinks; smooth keeps the art's size"
   );
}

void testSmoothExports(const Check& check)
{
   const auto folder = testTempRoot() / "smooth_export";
   auto project = makeSwingProject(folder);
   check(project.has_value(), "a project for the smooth exports opens");
   if (!project)
   {
      return;
   }
   const Animation& swing = project->spine.animations[0];
   const std::vector<const Animation*> animations{&swing};
   ExportSettings& e = project->settings.exports;
   e.pngSequences = true;
   e.videos = true;
   e.videoFormat = "apng";
   e.everySkin = true;
   const ExportReport report = exportAnimations(*project, animations, skinsToExport(*project, defaultSkin));
   check(report.errors.empty(), "the smooth exports write without errors");

   const size_t frameCount = swing.playbackFrames().size();
   std::vector<Image> frames;
   for (size_t i = 0; i < frameCount + 1; ++i)
   {
      char name[32];
      std::snprintf(name, sizeof(name), "swing_%04d.png", static_cast<int>(i));
      if (auto frame = loadPng(folder / "export" / "sequence" / "swing" / name))
      {
         frames.push_back(std::move(*frame));
      }
   }
   check((frameCount > 1) && (frames.size() == frameCount), "a PNG sequence holds every frame of one playthrough");
   const bool isSameSize =
      std::ranges::all_of(frames, [&](const Image& f) { return (f.width == frames[0].width) && (f.height == frames[0].height); });
   check(isSameSize, "every frame of a sequence has the same size, so the character stays in place");
   check(
      std::filesystem::exists(folder / "export" / "green" / "sequence" / "swing" / "swing_0000.png"), "every skin gets its own sequence"
   );
   check(std::filesystem::exists(folder / "export" / "video" / "swing.png"), "the video is written (as an animated PNG here)");

   const SmoothFrames normal = renderSmoothFrames(*project, swing, defaultSkin, 1.0);
   const SmoothFrames doubled = renderSmoothFrames(*project, swing, defaultSkin, 2.0);
   check(normal.frames.size() == frameCount, "smooth frames follow the playthrough");
   const bool isDoubled = (std::abs(doubled.frames[0].width - 2 * normal.frames[0].width) <= 6) &&
                          (std::abs(doubled.frames[0].height - 2 * normal.frames[0].height) <= 6);
   check(isDoubled, "the size setting scales the smooth frames");

   // Exports draw each frame in one pass, the editor in bands on every core: the same pictures.
   const SmoothFraming framing = frameAnimation(*project, swing, defaultSkin, 1.0);
   const std::vector<Pose> poses = framePoses(project->spine.rig, swing);
   const std::vector<int> playback = swing.playbackFrames();
   bool isSameAsEditor = (playback.size() == normal.frames.size());
   for (size_t index = 0; isSameAsEditor && (index < playback.size()); ++index)
   {
      isSameAsEditor = (renderSmooth(*project, poses[playback[index]], framing, defaultSkin).pixels == normal.frames[index].pixels);
   }
   check(isSameAsEditor, "exported smooth frames match the editor's picture pixel for pixel");
}

// The number of frames an animated PNG says it plays, or 0 when it is none.
size_t animatedPngFrameCount(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const size_t control = bytes.find("acTL");
   if ((control == std::string::npos) || (control + 8 > bytes.size()))
   {
      return 0;
   }
   size_t count = 0;
   for (size_t i = control + 4; i < control + 8; ++i)
   {
      count = (count << 8) | static_cast<unsigned char>(bytes[i]);
   }
   return count;
}

void testVideoLength(const Check& check)
{
   const auto folder = testTempRoot() / "video_length";
   auto project = makeSwingProject(folder);
   check(project.has_value(), "a project for the video length opens");
   if (!project)
   {
      return;
   }
   const Animation& swing = project->spine.animations[0];
   const std::vector<const Animation*> animations{&swing};
   ExportSettings& e = project->settings.exports;
   chooseOnlyFormats(e, {"video"});
   e.videoFormat = "apng";
   const auto video = folder / "export" / "video" / "swing.png";
   const size_t playthrough = swing.playbackFrames().size();

   exportAnimations(*project, animations, {defaultSkin});
   check(animatedPngFrameCount(video) == playthrough, "without a length, a video plays its animation once");

   constexpr double seconds = 10.0;
   e.videoSeconds = seconds;
   const ExportReport report = exportAnimations(*project, animations, {defaultSkin});
   const auto tenSecondsOfFrames = static_cast<size_t>(std::lround(seconds * millisecondsPerSecond / swing.frameMilliseconds));
   check(
      report.errors.empty() && (tenSecondsOfFrames > 2 * playthrough) && (animatedPngFrameCount(video) == tenSecondsOfFrames),
      "a video with a length loops its animation until it lasts that long"
   );

   e.videoSeconds = 0.01;
   exportAnimations(*project, animations, {defaultSkin});
   check(animatedPngFrameCount(video) == playthrough, "a length shorter than the animation still plays it in full");

   const std::vector<int> looped = videoFrameOrder(4, 100, 1.0, false);
   const std::vector<int> held = videoFrameOrder(4, 100, 1.0, true);
   check(
      (looped == std::vector<int>{0, 1, 2, 3, 0, 1, 2, 3, 0, 1}) && (held == std::vector<int>{0, 1, 2, 3, 3, 3, 3, 3, 3, 3}),
      "a looping animation starts over, one that plays once holds its last frame"
   );
}

void testSpineRuntimeExport(const Check& check)
{
   const auto folder = testTempRoot() / "spine_runtime";
   auto project = makeSwingProject(folder);
   check(project.has_value(), "a project for the runtime export opens");
   if (!project)
   {
      return;
   }
   project->settings.exports.spineRuntime = true;
   const ExportReport report = exportAnimations(*project, {&project->spine.animations[0]}, {defaultSkin});
   check(report.errors.empty(), "the runtime export writes without errors");
   std::ifstream in(folder / "export" / "rig.atlas");
   const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const ParsedAtlas atlas = parseAtlas(text);
   check(
      atlas.regions.contains("plank") && atlas.regions.contains("plank_green") && atlas.pageSizes.contains("rig.png"),
      "the atlas holds the parts of every skin, named as the skeleton names them"
   );
   check(loadPng(folder / "export" / "rig.png").has_value(), "the atlas page is written");
   const SpineLoadResult skeleton = loadSpineJson(folder / "export" / "rig.json", {});
   check(
      skeleton.ok && (skeleton.document.rig.bones.size() == 2) && (skeleton.document.rig.skins.size() == 1) &&
         (skeleton.document.animations.size() == 1),
      "the Spine JSON next to the atlas holds the rig, its skins and its animations"
   );

   setKey(project->spine.animations[0].bones[1].translate, 3, Vec2{5, 0});
   const OrderedJson runtime = runtimeSkeleton(*project);
   const OrderedJson& arm = runtime["animations"]["swing"]["bones"]["arm"];
   const OrderedJson& moves = arm["translate"];
   check(
      (moves.size() == 2) && !moves[0].contains("time") && (moves[0]["x"] == moves[1]["x"]),
      "a timeline that starts late holds its first key from the start in games, as in the editor"
   );
   check(arm["rotate"].size() == 2, "a timeline that starts at the start keeps its keys");
   check(runtime["skeleton"]["spine"].get<std::string>().starts_with("4.2."), "games get Spine 4.2 files unless asked otherwise");
   project->settings.exports.spineVersion = "4.1";
   check(
      runtimeSkeleton(*project)["skeleton"]["spine"].get<std::string>().starts_with("4.1."),
      "a game on a Spine 4.1 runtime gets a 4.1 file, which that runtime loads"
   );

   Rig& rig = project->spine.rig;
   rig.bones.push_back({.name = "hand", .parent = 1, .position = {64, 0}, .length = 20, .transform = TransformMode::NoScale});
   rig.ikConstraints.push_back({.name = "reach", .bones = {1, 2}, .target = 0});
   const auto mentionsReach = [](const ExportReport& exported)
   { return std::ranges::any_of(exported.notes, [](const std::string& note) { return note.find("reach") != std::string::npos; }); };
   check(
      !mentionsReach(exportAnimations(*project, {&project->spine.animations[0]}, {defaultSkin})),
      "Spine 4.1 games solve an IK whose bone inherits no scale, so the export says nothing"
   );
   project->settings.exports.spineVersion = "4.2";
   check(
      mentionsReach(exportAnimations(*project, {&project->spine.animations[0]}, {defaultSkin})),
      "the export warns that Spine 4.2 games skip an IK whose bone inherits no scale"
   );
}

// The mix preview's smooth canvas fits every animation the mix plays, at the size the panel has.
// A sprite sheet named like the skeleton keeps its file: the atlas page takes another name, which
// the .atlas text gives the runtime.
void testAtlasBesideSheetOfTheSameName(const Check& check)
{
   const auto folder = testTempRoot() / "atlas_beside_sheet";
   auto project = makeSwingProject(folder);
   check(project.has_value(), "a project for the sheet and atlas export opens");
   if (!project)
   {
      return;
   }
   project->settings.exports.engineSpriteset = true;
   project->settings.exports.spineRuntime = true;
   project->settings.exports.sheetName = "Rig";
   const ExportReport report = exportAnimations(*project, {&project->spine.animations[0]}, {defaultSkin});
   check(report.errors.empty(), "the sheet and the atlas export without errors");
   std::ifstream in(folder / "export" / "rig.atlas");
   const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   const auto sheet = loadPng(folder / "export" / "Rig.png");
   const auto page = loadPng(folder / "export" / "rig_atlas.png");
   check(parseAtlas(text).pageSizes.contains("rig_atlas.png") && page.has_value(), "the atlas page takes its own name next to the sheet");
   check(
      sheet.has_value() && page.has_value() && ((sheet->width != page->width) || (sheet->height != page->height)),
      "the sprite sheet is not written over by the atlas page"
   );
}

void testFramingSeveralAnimations(const Check& check)
{
   const auto example = Project::open(EXAMPLE_PROJECT_FILE);
   check(example.has_value() && (example->spine.animations.size() > 1), "the example character has several animations");
   if (!example || (example->spine.animations.size() < 2))
   {
      return;
   }
   const auto& animations = example->spine.animations;
   const SmoothFraming both = frameAnimations(*example, {&animations[0], &animations[1]}, defaultSkin, 1.0);
   bool fitsEach = true;
   for (const Animation& animation : {animations[0], animations[1]})
   {
      const SmoothFraming own = frameAnimation(*example, animation, defaultSkin, 1.0);
      fitsEach = fitsEach && (both.width >= own.width) && (both.height >= own.height);
   }
   check(fitsEach, "a canvas for two animations fits each of them");

   const Pose pose = samplePose(example->spine.rig, animations[1], 0);
   const SmoothFraming doubled = scaledFraming(both, 2.0);
   double coverage = 0;
   double doubledCoverage = 0;
   const auto [x, y] = coverageCentre(renderSmooth(*example, pose, both, defaultSkin), coverage);
   const auto [doubledX, doubledY] = coverageCentre(renderSmooth(*example, pose, doubled, defaultSkin), doubledCoverage);
   check(
      (doubled.width == both.width * 2) && (std::abs(doubledCoverage - coverage * 4) < 0.05 * doubledCoverage) &&
         (std::abs(doubledX - x * 2) < 1.0) && (std::abs(doubledY - y * 2) < 1.0),
      "a scaled canvas shows the same pose, bigger"
   );
}

// Pixel art is one kind of output: the example character makes it, a new character does not until
// a pixel art format is chosen.
void testPixelArtOutputIsChosen(const Check& check)
{
   const auto example = Project::open(EXAMPLE_PROJECT_FILE);
   check(example.has_value() && makesPixelArt(example->settings.exports), "the example character makes pixel art");

   Project created = Project::create(emptyTestFolder("pixel_output") / "hero.kinetik.json", "hero.json");
   ExportSettings& exports = created.settings.exports;
   check(!makesPixelArt(exports), "a new character makes no pixel art");
   check(
      std::ranges::any_of(exporters(), [&exports](const auto& exporter) { return exporter->isChosen(exports); }),
      "a new character still exports something"
   );
   findExporter("gif")->setChosen(exports, true);
   check(makesPixelArt(exports), "choosing a pixel art format turns pixel art on");
   findExporter("gif")->setChosen(exports, false);
   findExporter("spine")->setChosen(exports, true);
   check(!makesPixelArt(exports), "smooth formats are no pixel art");
}
}  // namespace

void testSmoothOutput(const Check& check)
{
   testPixelArtOutputIsChosen(check);
   testFramingSeveralAnimations(check);
   testAtlasPacking(check);
   testAnimatedPng(check);
   testSmoothRender(check);
   testSmoothExports(check);
   testVideoLength(check);
   testSpineRuntimeExport(check);
   testAtlasBesideSheetOfTheSameName(check);
}
