// Command line access to the same exports as the editor, for scripts and batch runs.
//
//    kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]
//    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
//    kinetik_cli mix <project> [--skin <name>] [mix ...]
//    kinetik_cli retarget <from project> <to project> [animation ...]
//
// --plugins <folder> loads the plugins in a folder first, so their export formats can be chosen.
//
// Without --skin, export writes the skins the project's export settings ask for; frame and mix
// render the default skin. Export writes the formats chosen in the project's export settings, or
// the ones --format names.

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/physics.h"
#include "core/project.h"
#include "core/retarget.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "io/command_line.h"
#include "io/utf8_path.h"
#include "pixel/frame_renderer.h"
#include "plugins/plugin_manager.h"

namespace
{
int printUsage()
{
   std::puts(
      "usage:\n"
      "  kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]\n"
      "  kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]\n"
      "  kinetik_cli mix <project> [--skin <name>] [mix ...]   GIFs of the mix preview's saved mixes\n"
      "  kinetik_cli retarget <from project> <to project> [animation ...]   copies animations, all by default\n"
      "  --plugins <folder>   loads the plugins in a folder first, for their export formats\n"
      "export formats, as the project's export settings or --format choose them:"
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
      const std::u8string text = path.u8string();
      std::printf("wrote %.*s\n", static_cast<int>(text.size()), reinterpret_cast<const char*>(text.data()));
   }
   for (const auto& note : report.notes)
   {
      std::printf("%s\n", note.c_str());
   }
   for (const auto& error : report.errors)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   return report.errors.empty() ? 0 : 1;
}

// Takes `<option> <value>` out of `args`; the value, if it was there.
std::optional<std::string> takeOption(std::vector<std::string>& args, std::string_view option)
{
   const auto it = std::ranges::find(args, option);
   if ((it == args.end()) || (std::next(it) == args.end()))
   {
      return std::nullopt;
   }
   std::string name = *std::next(it);
   args.erase(it, std::next(it, 2));
   return name;
}

// Chooses exactly the formats in the comma separated list of ids; false for an unknown id.
bool chooseFormats(ExportSettings& settings, const std::string& ids)
{
   std::vector<std::string> wanted;
   for (size_t start = 0; start <= ids.size();)
   {
      const size_t comma = std::min(ids.find(',', start), ids.size());
      wanted.push_back(ids.substr(start, comma - start));
      start = comma + 1;
   }
   if (const std::optional<std::string> unknown = chooseOnlyFormats(settings, wanted))
   {
      std::fprintf(stderr, "no export format %s\n", unknown->c_str());
      return false;
   }
   return true;
}

int runExport(const Project& project, const std::vector<std::string>& names, const std::vector<int>& skins)
{
   // Checked before anything is written: an export without animations still rewrites the sheets.
   for (const std::string& name : names)
   {
      if (findAnimation(project, name) == nullptr)
      {
         std::fprintf(stderr, "no animation %s\n", name.c_str());
         return 1;
      }
   }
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

// The frame `text` names when it is a whole number from 0 to the animation's last frame.
std::optional<int> parseFrame(const std::string& text, const Animation& animation)
{
   const char* const end = text.data() + text.size();
   int frame = 0;
   const auto [parsedUntil, error] = std::from_chars(text.data(), end, frame);
   if ((error != std::errc{}) || (parsedUntil != end) || (frame < 0) || (frame >= animation.frameCount))
   {
      return std::nullopt;
   }
   return frame;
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
   const std::optional<int> frame = parseFrame(args[1], *animation);
   if (!frame)
   {
      std::fprintf(
         stderr, "no frame %s in %s: frames go from 0 to %d\n", args[1].c_str(), animation->name.c_str(), animation->frameCount - 1
      );
      return 1;
   }
   const Pose pose = framePose(project.spine.rig, *animation, *frame);
   const CellLayout cell = project.cellOf(animation);
   bool ok = savePng(renderSprite(project, pose, cell, skin), utf8Path(args[2]));
   if (args.size() > 3)
   {
      ok = ok && savePng(renderLarge(project, pose, cell, skin), utf8Path(args[3]));
   }
   return ok ? 0 : 1;
}
// Copies animations of one character onto another (bones matched automatically) and saves it.
int runRetarget(const std::string& fromPath, const std::string& toPath, const std::vector<std::string>& names)
{
   auto from = Project::open(utf8Path(fromPath));
   auto to = Project::open(utf8Path(toPath));
   if (!from || !to)
   {
      std::fprintf(stderr, "%s\n", (!from ? from.error() : to.error()).c_str());
      return 1;
   }
   std::vector<Animation> chosen;
   for (const Animation& animation : from->spine.animations)
   {
      if (names.empty() || (std::ranges::find(names, animation.name) != names.end()))
      {
         chosen.push_back(animation);
      }
   }
   if (chosen.size() < std::max<size_t>(names.size(), 1))
   {
      std::fprintf(stderr, "%s has no such animation\n", fromPath.c_str());
      return 1;
   }
   const BoneMapping mapping = matchBones(from->spine.rig, to->spine.rig);
   RetargetResult result = retargetAnimations(from->spine.rig, chosen, to->spine.rig, mapping);
   std::printf("%d of %zu bones matched, %zu animations copied\n", mapping.matchedCount(), mapping.sourceOf.size(), chosen.size());
   for (const std::string& note : result.notes)
   {
      std::printf("  %s\n", note.c_str());
   }
   applyRetarget(to->spine.rig, to->spine.animations, std::move(result));
   return to->save() ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv)
{
   const std::vector<std::string> arguments = commandLineArguments(argc, argv);
   if (arguments.size() < 3)
   {
      return printUsage();
   }
   const std::string& command = arguments[1];
   if ((command == "retarget") && (arguments.size() >= 4))
   {
      return runRetarget(arguments[2], arguments[3], std::vector<std::string>(arguments.begin() + 4, arguments.end()));
   }
   auto project = Project::open(utf8Path(arguments[2]));
   if (!project)
   {
      std::fprintf(stderr, "%s\n", project.error().c_str());
      return 1;
   }
   std::vector<std::string> rest(arguments.begin() + 3, arguments.end());
   PluginManager plugins(nullptr);
   if (const std::optional<std::string> folder = takeOption(rest, "--plugins"))
   {
      plugins.loadFolders({utf8Path(*folder)});
      for (const auto& plugin : plugins.plugins())
      {
         if (!plugin->error().empty())
         {
            std::fprintf(stderr, "plugin %s: %s\n", plugin->name().c_str(), plugin->error().c_str());
         }
      }
   }
   const std::optional<std::string> skinName = takeOption(rest, "--skin");
   const std::optional<std::string> formats = takeOption(rest, "--format");
   if (formats && !chooseFormats(project->settings.exports, *formats))
   {
      return 1;
   }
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
