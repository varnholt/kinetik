#include "exporters/animation_exporters.h"

#include <cstdio>

#include "core/physics.h"
#include "exporters/gif_export.h"

namespace
{
std::string frameFileName(const std::string& name, int index)
{
   char number[16];
   std::snprintf(number, sizeof(number), "_%02d.png", index);
   return name + number;
}
}  // namespace

std::string_view GifExporter::id() const
{
   return "gif";
}

std::string_view GifExporter::label() const
{
   return "GIF per animation";
}

std::vector<std::string_view> GifExporter::fileKinds() const
{
   return {".gif"};
}

bool GifExporter::isChosen(const ExportSettings& settings) const
{
   return settings.gifs;
}

void GifExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.gifs = isChosen;
}

void GifExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   const ExportSettings& e = job.settings();
   const SpriteFrames& sprites = job.sprites(animation);
   const auto path = job.folder() / "gif" / (animation.name + ".gif");
   job.record(saveAnimatedGif(path, sprites.frames, sprites.durationsMs, e.gifScale, e.gifBackground), path);
}

std::string_view SpriteFramesExporter::id() const
{
   return "frames";
}

std::string_view SpriteFramesExporter::label() const
{
   return "Sprite PNG per frame";
}

std::vector<std::string_view> SpriteFramesExporter::fileKinds() const
{
   return {".png"};
}

bool SpriteFramesExporter::isChosen(const ExportSettings& settings) const
{
   return settings.spriteFrames;
}

void SpriteFramesExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.spriteFrames = isChosen;
}

void SpriteFramesExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   const SpriteFrames& sprites = job.sprites(animation);
   for (size_t i = 0; i < sprites.frames.size(); ++i)
   {
      job.writePng(sprites.frames[i], job.folder() / "frames" / animation.name / frameFileName(animation.name, static_cast<int>(i)));
   }
}

std::string_view LargeFramesExporter::id() const
{
   return "large";
}

std::string_view LargeFramesExporter::label() const
{
   return "Large-art PNG per frame";
}

std::vector<std::string_view> LargeFramesExporter::fileKinds() const
{
   return {".png"};
}

bool LargeFramesExporter::isChosen(const ExportSettings& settings) const
{
   return settings.largeFrames;
}

void LargeFramesExporter::setChosen(ExportSettings& settings, bool isChosen) const
{
   settings.largeFrames = isChosen;
}

void LargeFramesExporter::exportAnimation(ExportJob& job, const Animation& animation) const
{
   const Project& project = job.project();
   const CellLayout cell = project.cellOf(&animation);
   const std::vector<Pose> poses = framePoses(project.spine.rig, animation);
   for (int f = 0; f < animation.frameCount; ++f)
   {
      const Image large = renderLarge(project, poses[f], cell, job.skin(), true);
      job.writePng(large, job.folder() / "large" / animation.name / frameFileName(animation.name, f));
   }
}
