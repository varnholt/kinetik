#include "io/project_settings.h"

#include <fstream>

#include "io/json_member.h"
#include "pixel/palette.h"

namespace
{
using Json = nlohmann::ordered_json;

Vec2 readVec(const Json& j, Vec2 fallback)
{
   return (j.is_array() && (j.size() == 2)) ? Vec2{j[0].get<double>(), j[1].get<double>()} : fallback;
}

Json writeVec(Vec2 v)
{
   return Json::array({v.x, v.y});
}

CellLayout readCell(const Json& j, const CellLayout& fallback)
{
   CellLayout cell = fallback;
   if (j.contains("cell") && j["cell"].is_array() && (j["cell"].size() == 2))
   {
      cell.width = j["cell"][0].get<int>();
      cell.height = j["cell"][1].get<int>();
   }
   cell.origin = readVec(j.value("origin", Json()), cell.origin);
   return cell;
}

void writeCell(Json& j, const CellLayout& cell)
{
   j["cell"] = Json::array({cell.width, cell.height});
   j["origin"] = writeVec(cell.origin);
}

void readPixel(const Json& j, PixelSettings& pixel)
{
   pixel.scale = j.value("scale", pixel.scale);
   pixel.cell = readCell(j, pixel.cell);
   if (j.contains("grid_phase"))
   {
      pixel.gridPhase = readVec(j["grid_phase"], {});
   }
   pixel.markerSlot = j.value("marker_slot", pixel.markerSlot);
   pixel.palette = j.value("palette", pixel.palette);
   pixel.shrink.innerLineShare = j.value("inner_line_share", pixel.shrink.innerLineShare);
   pixel.shrink.drawOutline = j.value("outline", pixel.shrink.drawOutline);
   pixel.shrink.soleColors.clear();
   for (const auto& c : j.value("sole_colors", Json::array()))
   {
      pixel.shrink.soleColors.push_back(parseHexColor(c.get<std::string>()));
   }
   pixel.shrink.scale = pixel.scale;
}

Json writePixel(const PixelSettings& pixel)
{
   Json j;
   j["scale"] = pixel.scale;
   writeCell(j, pixel.cell);
   if (pixel.gridPhase)
   {
      j["grid_phase"] = writeVec(*pixel.gridPhase);
   }
   j["marker_slot"] = pixel.markerSlot;
   j["palette"] = pixel.palette;
   j["inner_line_share"] = pixel.shrink.innerLineShare;
   j["outline"] = pixel.shrink.drawOutline;
   Json soles = Json::array();
   for (const Rgba& c : pixel.shrink.soleColors)
   {
      soles.push_back(toHexColor(c));
   }
   j["sole_colors"] = soles;
   return j;
}

void readAtlas(const Json& j, AtlasSettings& a)
{
   a.padding = j.value("padding", a.padding);
   a.maxPageSize = j.value("max_page_size", a.maxPageSize);
   a.powerOfTwo = j.value("power_of_two", a.powerOfTwo);
   a.rotate = j.value("rotate", a.rotate);
   a.trim = j.value("trim", a.trim);
}

Json writeAtlas(const AtlasSettings& a)
{
   return Json{
      {"padding", a.padding},
      {"max_page_size", a.maxPageSize},
      {"power_of_two", a.powerOfTwo},
      {"rotate", a.rotate},
      {"trim", a.trim},
   };
}

void readExports(const Json& j, ExportSettings& e)
{
   e.folder = j.value("folder", e.folder);
   e.sheetName = j.value("sheet_name", e.sheetName);
   e.namePrefix = j.value("name_prefix", e.namePrefix);
   e.engineTexture = j.value("engine_texture", e.engineTexture);
   e.bothDirections = j.value("both_directions", e.bothDirections);
   e.mergeIdenticalFrames = j.value("merge_identical_frames", e.mergeIdenticalFrames);
   e.everySkin = j.value("every_skin", e.everySkin);
   e.engineSpriteset = j.value("engine_spriteset", e.engineSpriteset);
   e.asepriteSheet = j.value("aseprite_sheet", e.asepriteSheet);
   e.gifs = j.value("gifs", e.gifs);
   e.spriteFrames = j.value("sprite_frames", e.spriteFrames);
   e.largeFrames = j.value("large_frames", e.largeFrames);
   e.spineRuntime = j.value("spine_runtime", e.spineRuntime);
   e.spineVersion = j.value("spine_version", e.spineVersion);
   e.pngSequences = j.value("png_sequences", e.pngSequences);
   e.videos = j.value("videos", e.videos);
   e.webPage = j.value("web_page", e.webPage);
   e.gifScale = j.value("gif_scale", e.gifScale);
   e.smoothScale = j.value("smooth_scale", e.smoothScale);
   e.videoFormat = j.value("video_format", e.videoFormat);
   e.videoSeconds = j.value("video_seconds", e.videoSeconds);
   readAtlas(j.value("atlas", Json::object()), e.atlas);
   e.pluginFormats = j.value("plugin_formats", e.pluginFormats);
   if (j.contains("gif_background"))
   {
      e.gifBackground = parseHexColor(j["gif_background"].get<std::string>());
   }
}

Json writeExports(const ExportSettings& e)
{
   Json j{
      {"folder", e.folder},
      {"sheet_name", e.sheetName},
      {"name_prefix", e.namePrefix},
      {"engine_texture", e.engineTexture},
      {"both_directions", e.bothDirections},
      {"merge_identical_frames", e.mergeIdenticalFrames},
      {"every_skin", e.everySkin},
      {"engine_spriteset", e.engineSpriteset},
      {"aseprite_sheet", e.asepriteSheet},
      {"gifs", e.gifs},
      {"sprite_frames", e.spriteFrames},
      {"large_frames", e.largeFrames},
      {"spine_runtime", e.spineRuntime},
      {"spine_version", e.spineVersion},
      {"png_sequences", e.pngSequences},
      {"videos", e.videos},
      {"web_page", e.webPage},
      {"gif_scale", e.gifScale},
      {"gif_background", toHexColor(e.gifBackground)},
      {"smooth_scale", e.smoothScale},
      {"video_format", e.videoFormat},
      {"video_seconds", e.videoSeconds},
      {"atlas", writeAtlas(e.atlas)},
   };
   if (!e.pluginFormats.empty())
   {
      j["plugin_formats"] = e.pluginFormats;
   }
   return j;
}

AnimationTiming readTiming(const Json& j, const CellLayout& defaultCell)
{
   AnimationTiming t;
   t.frameMilliseconds = j.value("frame_ms", 0.0);
   t.frameCount = j.value("frames", 0);
   t.loopMode = loopModeFromName(j.value("loop", "loop"));
   t.facesRight = (j.value("faces", "right") == "right");
   if (j.contains("cell"))
   {
      t.cell = readCell(j, defaultCell);
   }
   return t;
}

Json writeTiming(const AnimationTiming& t)
{
   Json j{
      {"frames", t.frameCount},
      {"frame_ms", t.frameMilliseconds},
      {"loop", loopModeName(t.loopMode)},
      {"faces", t.facesRight ? "right" : "left"}
   };
   if (t.cell)
   {
      writeCell(j, *t.cell);
   }
   return j;
}
LayerSource readLayerSource(const Json& j)
{
   LayerSource source;
   source.file = j.value("file", "");
   source.rootOnCanvas = readVec(j.value("root", Json()), {});
   for (const auto& [name, box] : memberOrEmptyObject(j, "parts").items())
   {
      if (box.is_array() && (box.size() == 4))
      {
         source.parts[name] = {box[0].get<int>(), box[1].get<int>(), box[2].get<int>(), box[3].get<int>()};
      }
   }
   return source;
}

Json writeLayerSource(const LayerSource& source)
{
   Json parts = Json::object();
   for (const auto& [name, box] : source.parts)
   {
      parts[name] = Json::array({box.left, box.top, box.width, box.height});
   }
   return Json{{"file", source.file}, {"root", writeVec(source.rootOnCanvas)}, {"parts", parts}};
}
}  // namespace

std::string loopModeName(LoopMode mode)
{
   switch (mode)
   {
      case LoopMode::Loop:
         return "loop";
      case LoopMode::PingPong:
         return "pingpong";
      case LoopMode::Once:
         return "once";
   }
   return "loop";
}

LoopMode loopModeFromName(const std::string& name)
{
   if (name == "pingpong")
   {
      return LoopMode::PingPong;
   }
   return (name == "once") ? LoopMode::Once : LoopMode::Loop;
}

std::optional<ProjectSettings> loadProjectSettings(const std::filesystem::path& path)
{
   std::ifstream in(path);
   if (!in)
   {
      return std::nullopt;
   }
   const Json j = Json::parse(in, nullptr, false);
   if (j.is_discarded() || !j.contains("skeleton"))
   {
      return std::nullopt;
   }
   ProjectSettings s;
   s.skeleton = j["skeleton"].get<std::string>();
   readPixel(j.value("pixel", Json::object()), s.pixel);
   readExports(j.value("export", Json::object()), s.exports);
   const Json reference = j.value("reference", Json::object());
   s.reference.sheet = reference.value("sheet", "");
   s.reference.animations = reference.value("animations", "");
   s.reference.animation = reference.value("animation", "");
   s.shownSkin = j.value("shown_skin", "");
   for (const auto& [name, timing] : memberOrEmptyObject(j, "animations").items())
   {
      s.timings[name] = readTiming(timing, s.pixel.cell);
   }
   s.layerSource = readLayerSource(j.value("layers", Json::object()));
   s.poses = j.value("poses", Json::array());
   s.mixes = j.value("mixes", Json::array());
   s.meshDetails = j.value("mesh_details", s.meshDetails);
   return s;
}

nlohmann::ordered_json toJson(const ProjectSettings& s)
{
   Json j;
   j["skeleton"] = s.skeleton;
   j["pixel"] = writePixel(s.pixel);
   j["export"] = writeExports(s.exports);
   j["reference"] = Json{{"sheet", s.reference.sheet}, {"animations", s.reference.animations}, {"animation", s.reference.animation}};
   if (!s.shownSkin.empty())
   {
      j["shown_skin"] = s.shownSkin;
   }
   Json animations = Json::object();
   for (const auto& [name, timing] : s.timings)
   {
      animations[name] = writeTiming(timing);
   }
   j["animations"] = animations;
   if (!s.layerSource.file.empty())
   {
      j["layers"] = writeLayerSource(s.layerSource);
   }
   j["poses"] = s.poses;
   j["mixes"] = s.mixes;
   j["mesh_details"] = s.meshDetails;
   return j;
}

bool saveProjectSettings(const ProjectSettings& settings, const std::filesystem::path& path)
{
   std::ofstream out(path);
   if (!out)
   {
      return false;
   }
   out << toJson(settings).dump(1) << '\n';
   return static_cast<bool>(out);
}
