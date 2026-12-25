#include <algorithm>
#include <cmath>
#include <sstream>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/physics.h"
#include "core/rasterizer.h"
#include "editor/editor.h"
#include "link/link_protocol.h"
#include "pixel/frame_renderer.h"

// Looking at the character: a picture of a frame or the setup pose, as a PNG the agent can see,
// with the bones drawn over it and how its pixels map to rig space.

namespace
{
// Agents see small pictures badly; smaller ones are enlarged by whole pixels to about this size.
constexpr int smallestLongSide = 512;
// Room around the character when the picture fits it.
constexpr double fitMargin = 24;
// Drawn under the character, so dark parts show whatever the agent's viewer puts behind.
constexpr Rgba background{200, 200, 200, 255};
constexpr Rgba boneColor{230, 120, 0, 255};
constexpr Rgba pivotColor{255, 255, 255, 255};
constexpr Rgba ikTargetColor{0, 150, 230, 255};
constexpr double boneHalfWidth = 1.5;
constexpr double pivotRadius = 3.5;
constexpr double ikTargetRadius = 5;

// `view` followed by a uniform scale of the picture.
Affine scaledBy(Affine view, double factor)
{
   view.a *= factor;
   view.b *= factor;
   view.c *= factor;
   view.d *= factor;
   view.tx *= factor;
   view.ty *= factor;
   return view;
}

void drawDisc(Image& image, Vec2 centre, double radius, Rgba color)
{
   const int minX = std::max(0, static_cast<int>(std::floor(centre.x - radius)));
   const int maxX = std::min(image.width - 1, static_cast<int>(std::ceil(centre.x + radius)));
   const int minY = std::max(0, static_cast<int>(std::floor(centre.y - radius)));
   const int maxY = std::min(image.height - 1, static_cast<int>(std::ceil(centre.y + radius)));
   for (int y = minY; y <= maxY; ++y)
   {
      for (int x = minX; x <= maxX; ++x)
      {
         if (std::hypot((x + 0.5) - centre.x, (y + 0.5) - centre.y) <= radius)
         {
            image.at(x, y) = color;
         }
      }
   }
}

void drawLine(Image& image, Vec2 from, Vec2 to, double halfWidth, Rgba color)
{
   const int steps = std::max(1, static_cast<int>(std::ceil(lengthOf(to - from))));
   for (int i = 0; i <= steps; ++i)
   {
      drawDisc(image, from + (to - from) * (static_cast<double>(i) / steps), halfWidth, color);
   }
}

// Bones as lines from pivot to tip with a dot on the pivot; IK targets (what moves a hand or
// foot) as rings.
void drawBones(const Rig& rig, const WorldPose& world, const Affine& view, Image& image)
{
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int bone = static_cast<int>(i);
      const Vec2 pivot = view.apply(world.origin(bone));
      if (rig.isIkTarget(bone))
      {
         drawDisc(image, pivot, ikTargetRadius, ikTargetColor);
         drawDisc(image, pivot, ikTargetRadius - 2, background);
         continue;
      }
      drawLine(image, pivot, view.apply(world.tip(bone, rig.bones[bone].length)), boneHalfWidth, boneColor);
      drawDisc(image, pivot, pivotRadius, pivotColor);
   }
}

// The canvas area that holds the drawn character and every bone.
CanvasBounds characterBounds(const Project& project, const Pose& pose, const WorldPose& world, const RenderOptions& options)
{
   const Rig& rig = project.spine.rig;
   const auto lookup = [&project](const std::string& name) { return project.image(name); };
   std::optional<CanvasBounds> bounds = drawnBounds(rig, pose, world, lookup, options);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      for (const Vec2 point : {world.origin(static_cast<int>(i)), world.tip(static_cast<int>(i), rig.bones[i].length)})
      {
         const Vec2 p = options.view.apply(point);
         const CanvasBounds dot{p.x, p.y, p.x, p.y};
         bounds = bounds ? united(*bounds, dot) : dot;
      }
   }
   return bounds.value_or(CanvasBounds{});
}

struct Picture
{
   Image image;
   Affine view;  // rig space to picture pixels
};

Picture renderPicture(const Project& project, const Pose& pose, const CellLayout& cell, int skin, bool fitsCharacter, bool showsBones)
{
   const Rig& rig = project.spine.rig;
   const WorldPose world = solveWorld(rig, pose, skin);
   RenderOptions options;
   options.view = project.canvasView(cell);
   options.hiddenSlot = project.markerSlot();
   options.skin = skin;
   const int scale = project.settings.pixel.scale;
   Image canvas(cell.width * scale, cell.height * scale);
   if (fitsCharacter)
   {
      const CanvasBounds bounds = characterBounds(project, pose, world, options);
      options.view.tx += fitMargin - bounds.minX;
      options.view.ty += fitMargin - bounds.minY;
      canvas = Image(
         static_cast<int>(std::ceil(bounds.maxX - bounds.minX + 2 * fitMargin)),
         static_cast<int>(std::ceil(bounds.maxY - bounds.minY + 2 * fitMargin))
      );
   }
   canvas.clear(background);
   renderPose(rig, pose, world, [&project](const std::string& name) { return project.image(name); }, options, canvas);
   if (showsBones)
   {
      drawBones(rig, world, options.view, canvas);
   }
   return {std::move(canvas), options.view};
}

// Sprite pixels as the pixel art exports draw them, shown over the background.
Picture renderPixelArt(const Project& project, const Pose& pose, const CellLayout& cell, int skin)
{
   const Image sprite = renderSprite(project, pose, cell, skin);
   Image shown(sprite.width, sprite.height);
   shown.clear(background);
   blendOver(sprite, shown, 0, 0);
   return {std::move(shown), scaledBy(project.canvasView(cell), 1.0 / project.settings.pixel.scale)};
}

Picture enlargedIfSmall(Picture picture)
{
   const int longSide = std::max(picture.image.width, picture.image.height);
   const int factor = (longSide > 0) ? std::max(1, smallestLongSide / longSide) : 1;
   if (factor > 1)
   {
      picture.image = scaledNearest(picture.image, factor);
      picture.view = scaledBy(picture.view, factor);
   }
   return picture;
}

std::string mappingNote(const Picture& picture)
{
   const Affine& v = picture.view;
   std::ostringstream note;  // six significant digits, like %g
   note << picture.image.width << " x " << picture.image.height << " pixels. A rig point (x, y) shows at picture pixel (" << v.a
        << " * x + " << v.tx << ", " << v.d << " * y + " << v.ty << "); x to the right, y down in the picture, y up in rig space.";
   return note.str();
}
}  // namespace

void AgentTools::addLookTools()
{
   add(
      {"editor_screenshot", "PNG of the visible live editor window including panels.", objectSchema(Json::object())},
      [this](const Json&)
      {
         const Image image = _editor.captureWindow ? _editor.captureWindow() : Image{};
         if (image.isEmpty())
         {
            throw ToolError("Connect to a visible desktop editor with use_open_editor first");
         }
         Json result = textResult("Editor window");
         result["content"].push_back({{"type", "image"}, {"data", encodeBase64(pngBytes(image))}, {"mimeType", "image/png"}});
         return result;
      }
   );
   add(
      {"appearance",
       "How the editor looks: the theme (dark, light, or system to follow the computer's setting), the interface text size "
       "(1 is 100 %, from 0.8 to 1.6) and the accent colour (#rrggbb or a name: blue, violet, teal, green, orange, pink). "
       "Changes what is given and keeps it for the next sessions; without arguments it only reports. Renders and exports "
       "look the same in every theme.",
       objectSchema(
          {{"theme", stringProperty("Optional: dark, light or system")},
           {"text_size", numberProperty("Optional: interface text size, 1 for 100 %")},
           {"accent", stringProperty("Optional: accent colour, #rrggbb or a name")}}
       )},
      [this](const Json& arguments)
      {
         Appearance appearance = _editor.appearance();
         if (arguments.contains("theme"))
         {
            const auto theme = parseThemeName(arguments["theme"].get<std::string>());
            if (!theme)
            {
               throw ToolError("theme must be dark, light or system");
            }
            appearance.theme = *theme;
         }
         if (arguments.contains("text_size"))
         {
            appearance.textSize = clampTextSize(arguments["text_size"].get<float>());
         }
         if (arguments.contains("accent"))
         {
            const auto accent = parseAccent(arguments["accent"].get<std::string>());
            if (!accent)
            {
               throw ToolError("accent must be #rrggbb or one of blue, violet, teal, green, orange, pink");
            }
            appearance.accent = *accent;
         }
         _editor.setAppearance(appearance);
         const Appearance& kept = _editor.appearance();
         const Json report = {{"theme", themeName(kept.theme)}, {"text_size", readable(kept.textSize)}, {"accent", accentHex(kept.accent)}};
         return textResult(report.dump());
      }
   );
   add(
      {"render",
       "A picture of the character to look at: a frame of an animation, or the setup pose (the rig itself) without one. "
       "Bones show as orange lines from a white pivot dot to their tip, IK targets (what moves hands and feet) as blue rings. "
       "The text says how picture pixels map to rig space, for placing pivots and parts.",
       objectSchema(
          {{"animation", stringProperty("Optional: the animation; without it the setup pose")},
           {"frame", integerProperty("Optional: the frame (default 0)")},
           {"skin", stringProperty("Optional: the skin (default the one the editor shows)")},
           {"bones", booleanProperty("Optional: draw the bones (default true)")},
           {"fit", booleanProperty("Optional: frame the whole character (default true); false shows the export cell")},
           {"pixel_art", booleanProperty("Optional: the sprite as the pixel art exports draw it, in the export cell")}}
       )},
      [this](const Json& arguments)
      {
         const Project& project = openProject(_editor);
         const Rig& rig = project.spine.rig;
         const Animation* animation = nullptr;
         if (arguments.contains("animation"))
         {
            animation = &project.spine.animations[animationNamed(project, arguments["animation"].get<std::string>())];
         }
         const int frame = arguments.value("frame", 0);
         const Pose pose = (animation != nullptr) ? framePose(rig, *animation, frame) : setupPose(rig);
         const CellLayout cell = project.cellOf(animation);
         const int skin = arguments.contains("skin") ? skinNamed(rig, arguments["skin"].get<std::string>()) : _editor.shownSkin();
         const Picture picture = enlargedIfSmall(
            arguments.value("pixel_art", false)
               ? renderPixelArt(project, pose, cell, skin)
               : renderPicture(project, pose, cell, skin, arguments.value("fit", true), arguments.value("bones", true))
         );
         const std::string shown = (animation != nullptr) ? (animation->name + " frame " + std::to_string(frame)) : "The setup pose";
         Json result = textResult(shown + ": " + mappingNote(picture));
         result["content"].push_back({{"type", "image"}, {"data", encodeBase64(pngBytes(picture.image))}, {"mimeType", "image/png"}});
         return result;
      }
   );
}
