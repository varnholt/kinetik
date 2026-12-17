// Command line access to the same exports as the editor, for scripts and batch runs.
//
//    kinetik_cli export <project> [animation ...]
//    kinetik_cli frame <project> <animation> <frame> <sprite.png> [large.png]
//    kinetik_cli mix <project> [mix ...]

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/project.h"
#include "exporters/export_all.h"
#include "pixel/frame_renderer.h"

namespace
{
int printUsage()
{
   std::puts(
      "usage:\n"
      "  kinetik_cli export <project> [animation ...]\n"
      "  kinetik_cli frame <project> <animation> <frame> <sprite.png> [large.png]\n"
      "  kinetik_cli mix <project> [mix ...]   GIFs of the mix preview's saved mixes"
   );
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

int runExport(const Project& project, const std::vector<std::string>& names)
{
   std::vector<const Animation*> animations;
   for (const Animation& a : project.spine.animations)
   {
      if (names.empty() || (std::ranges::find(names, a.name) != names.end()))
      {
         animations.push_back(&a);
      }
   }
   return printReport(exportAnimations(project, animations));
}

// Mixes are picked by the name shown on their tab in the preview.
int runMix(const Project& project, const std::vector<std::string>& names)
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
   return printReport(exportMixGifs(project, mixes));
}

int runFrame(const Project& project, const std::vector<std::string>& args)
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
   const Pose pose = samplePose(project.spine.rig, *animation, std::stoi(args[1]));
   const CellLayout cell = project.cellOf(animation);
   bool ok = savePng(renderSprite(project, pose, cell), args[2]);
   if (args.size() > 3)
   {
      ok = ok && savePng(renderLarge(project, pose, cell), args[3]);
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
   const std::vector<std::string> rest(argv + 3, argv + argc);
   if (command == "export")
   {
      return runExport(*project, rest);
   }
   if (command == "frame")
   {
      return runFrame(*project, rest);
   }
   if (command == "mix")
   {
      return runMix(*project, rest);
   }
   return printUsage();
}
