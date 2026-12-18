// Command line access to the same exports as the editor, for scripts and batch runs.
//
//    kinetik_cli export <project> [--skin <name>] [animation ...]
//    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
//    kinetik_cli mix <project> [--skin <name>] [mix ...]
//
// Without --skin, export writes the skins the project's export settings ask for; frame and mix
// render the default skin. Export writes the formats chosen in the project's export settings.

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "core/physics.h"
#include "core/project.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "pixel/frame_renderer.h"

namespace
{
int printUsage()
{
   std::puts(
      "usage:\n"
      "  kinetik_cli export <project> [--skin <name>] [animation ...]\n"
      "  kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]\n"
      "  kinetik_cli mix <project> [--skin <name>] [mix ...]   GIFs of the mix preview's saved mixes\n"
      "export formats, as the project's export settings choose them:"
   );
   for (const auto& exporter : exporters())
   {
      std::printf("  %-10s %s\n", std::string(exporter->id()).c_str(), std::string(exporter->label()).c_str());
   }
   return 2;
}

const Animation* findAnimation(const Project& project, const std::string& name)
{
   for (const Animation& a : project.spine.animations)
   {
      if (a.name == name)
      {
         return &a;
      }
   }
   return nullptr;
}

int printReport(const ExportReport& report)
{
   for (const auto& path : report.written)
   {
      std::printf("wrote %s\n", path.string().c_str());
   }
   for (const auto& error : report.errors)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   return report.errors.empty() ? 0 : 1;
}

// Takes `--skin <name>` out of `args`; the name, if it was there.
std::optional<std::string> takeSkinOption(std::vector<std::string>& args)
{
   const auto it = std::ranges::find(args, "--skin");
   if ((it == args.end()) || (std::next(it) == args.end()))
   {
      return std::nullopt;
   }
   std::string name = *std::next(it);
   args.erase(it, std::next(it, 2));
   return name;
}

int runExport(const Project& project, const std::vector<std::string>& names, const std::vector<int>& skins)
{
   std::vector<const Animation*> animations;
   for (const Animation& a : project.spine.animations)
   {
      if (names.empty() || (std::ranges::find(names, a.name) != names.end()))
      {
         animations.push_back(&a);
      }
   }
   return printReport(exportAnimations(project, animations, skins));
}

// Mixes are picked by the name shown on their tab in the preview.
int runMix(const Project& project, const std::vector<std::string>& names, int skin)
{
   std::vector<const MixSetup*> mixes;
   for (const MixSetup& mix : project.mixSetups)
   {
      if (names.empty() || (std::ranges::find(names, mixLabel(mix, project.spine.animations)) != names.end()))
      {
         mixes.push_back(&mix);
      }
   }
   if (mixes.empty())
   {
      std::fprintf(stderr, "no matching mix: save one in the editor's Mix preview first\n");
      return 1;
   }
   return printReport(exportMixGifs(project, mixes, skin));
}

int runFrame(const Project& project, const std::vector<std::string>& args, int skin)
{
   if (args.size() < 3)
   {
      return printUsage();
   }
   const Animation* animation = findAnimation(project, args[0]);
   if (animation == nullptr)
   {
      std::fprintf(stderr, "no animation %s\n", args[0].c_str());
      return 1;
   }
   const Pose pose = framePose(project.spine.rig, *animation, std::stoi(args[1]));
   const CellLayout cell = project.cellOf(animation);
   bool ok = savePng(renderSprite(project, pose, cell, skin), args[2]);
   if (args.size() > 3)
   {
      ok = ok && savePng(renderLarge(project, pose, cell, skin), args[3]);
   }
   return ok ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv)
{
   if (argc < 3)
   {
      return printUsage();
   }
   const std::string command = argv[1];
   auto project = Project::open(argv[2]);
   if (!project)
   {
      std::fprintf(stderr, "%s\n", project.error().c_str());
      return 1;
   }
   std::vector<std::string> rest(argv + 3, argv + argc);
   const std::optional<std::string> skinName = takeSkinOption(rest);
   const std::optional<int> skin = project->spine.rig.findSkin(skinName.value_or(defaultSkinName));
   if (!skin)
   {
      std::fprintf(stderr, "no skin %s\n", skinName->c_str());
      return 1;
   }
   if (command == "export")
   {
      return runExport(*project, rest, skinName ? std::vector<int>{*skin} : skinsToExport(*project, defaultSkin));
   }
   if (command == "frame")
   {
      return runFrame(*project, rest, *skin);
   }
   if (command == "mix")
   {
      return runMix(*project, rest, *skin);
   }
   return printUsage();
}
