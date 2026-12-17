// Command line access to the same exports as the editor, for scripts and batch runs.
//
//    pixelpuppet_cli export <project> [animation ...]
//    pixelpuppet_cli frame <project> <animation> <frame> <sprite.png> [large.png]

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
   std::puts("usage:\n"
             "  pixelpuppet_cli export <project> [animation ...]\n"
             "  pixelpuppet_cli frame <project> <animation> <frame> <sprite.png> [large.png]");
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
   const ExportReport report = exportAnimations(project, animations);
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
   return printUsage();
}
