// Plugins: scripts and compiled add-ons loaded from folders, exporting, editing and drawing.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "check.h"
#include "core/project.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "plugins/native_plugin.h"
#include "plugins/plugin_manager.h"

#ifdef KINETIK_HAS_EDITOR
#include "editor/editor.h"
#include "editor/editor_plugins.h"
#endif

namespace
{
std::filesystem::path testFolder(const std::string& name)
{
   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "plugins" / name;
   std::filesystem::remove_all(folder);
   std::filesystem::create_directories(folder);
   return folder;
}

std::string readText(const std::filesystem::path& file)
{
   std::ifstream in(file, std::ios::binary);
   std::stringstream text;
   text << in.rdbuf();
   return text.str();
}

const Plugin* pluginNamed(const PluginManager& manager, const std::string& name)
{
   for (const auto& plugin : manager.plugins())
   {
      if (plugin->name() == name)
      {
         return plugin.get();
      }
   }
   return nullptr;
}

// The example project exporting only the format `id` into `folder`, its first animation.
ExportReport exportWith(const std::string& id, const std::filesystem::path& folder, std::string& animationName)
{
   auto project = Project::open(EXAMPLE_PROJECT_FILE);
   if (!project)
   {
      return {};
   }
   project->settings.exports.folder = folder.string();
   for (const auto& exporter : exporters())
   {
      exporter->setChosen(project->settings.exports, exporter->id() == id);
   }
   const Animation& animation = project->spine.animations.front();
   animationName = animation.name;
   return exportAnimations(*project, {&animation}, {defaultSkin});
}

void testScriptExporter(const Check& check)
{
   {
      PluginManager manager(nullptr);
      manager.loadFolders({EXAMPLE_PLUGINS_FOLDER});
      const Plugin* frameList = pluginNamed(manager, "frame_list");
      check((manager.plugins().size() == 3) && (frameList != nullptr) && frameList->isLoaded(), "the example scripts load");
      check(
         std::ranges::all_of(manager.plugins(), [](const auto& p) { return p->error().empty(); }), "the example scripts load without errors"
      );
      check(findExporter("frame_list") != nullptr, "a script's export format joins the registry");

      const auto folder = testFolder("frame_list");
      std::string animation;
      const ExportReport report = exportWith("frame_list", folder, animation);
      const std::string json = readText(folder / "frame_list" / (animation + ".json"));
      check(report.errors.empty() && (json.find("\"frames\"") != std::string::npos), "a script exporter writes its JSON file");
      check(std::filesystem::exists(folder / "frame_list" / (animation + "_01.png")), "a script exporter writes the rendered sprites");
   }
   check(findExporter("frame_list") == nullptr, "an unloaded script takes its export format away");
}

void testBrokenScripts(const Check& check)
{
   PluginManager manager(nullptr);
   manager.loadFolders({TEST_PLUGINS_FOLDER});
   const Plugin* broken = pluginNamed(manager, "broken");
   check(
      (broken != nullptr) && !broken->isLoaded() && (broken->error().find("does_not_exist") != std::string::npos),
      "a broken script is reported with its mistake and not loaded"
   );
   check((broken != nullptr) && broken->commands().empty(), "a broken script leaves nothing registered");
   const Plugin* runaway = pluginNamed(manager, "runaway");
   check((runaway != nullptr) && runaway->isLoaded(), "a broken script does not stop the others");
}

void testNativeAddOns(const Check& check)
{
   {
      NativePlugin addOn(SPRITE_COUNT_ADDON);
      check(addOn.load() && (findExporter("sprite_count") != nullptr), "a compiled add-on loads and adds its export format");
      const auto folder = testFolder("sprite_count");
      std::string animation;
      const ExportReport report = exportWith("sprite_count", folder, animation);
      const std::string text = readText(folder / "sprite_count" / (animation + ".txt"));
      check(report.errors.empty() && (text.find(animation + ": ") == 0), "a compiled add-on's exporter writes its file");
   }
   check(findExporter("sprite_count") == nullptr, "an unloaded add-on takes its export format away");

   NativePlugin wrongVersion(WRONG_VERSION_ADDON);
   check(
      !wrongVersion.load() && (wrongVersion.error().find("interface") != std::string::npos),
      "an add-on made for another plugin interface is refused"
   );
}

#ifdef KINETIK_HAS_EDITOR
// Records what a plugin panel draws.
class RecordingUi : public PanelUi
{
public:
   std::string labels;

   void label(const std::string& text) override
   {
      labels += text + "\n";
   }

   bool button(const std::string&) override
   {
      return false;
   }

   bool slider(const std::string&, double&, double, double) override
   {
      return false;
   }

   bool checkbox(const std::string&, bool&) override
   {
      return false;
   }

   bool textField(const std::string&, std::string&) override
   {
      return false;
   }

   void image(const std::filesystem::path&, double) override
   {
   }
};

// The first rotate key of the first bone that has one in `animation`.
const Key<double>* firstRotateKey(const Animation& animation)
{
   for (const auto& [bone, timelines] : animation.bones)
   {
      if (!timelines.rotate.empty())
      {
         return &timelines.rotate.front();
      }
   }
   return nullptr;
}

void testEditorPlugins(const Check& check)
{
   const auto settingsFolder = testFolder("editor_settings");
   Editor editor(settingsFolder);
   editor.openProject(EXAMPLE_PROJECT_FILE);
   editor.plugins().load({EXAMPLE_PLUGINS_FOLDER});
   editor.selectAnimation(0);
   check(editor.findCommand("Mirror animation") != nullptr, "a script command joins the command palette");

   const double before = firstRotateKey(*editor.animation())->value;
   editor.runCommand("Mirror animation");
   const double mirrored = firstRotateKey(*editor.animation())->value;
   check((before != 0) && (mirrored == -before), "a script command edits the animation");
   check(editor.nextUndoLabel().find("mirror") == 0, "a script edit is one undo step with the script's label");
   editor.undo();
   check(firstRotateKey(*editor.animation())->value == before, "undo takes a script edit back");

   RecordingUi ui;
   editor.plugins().drawPanel("Bone count", ui);
   check(
      ui.labels.find("Bones: " + std::to_string(editor.rig().bones.size())) != std::string::npos,
      "a script panel shows what it reads from the project"
   );

   const auto folder = testFolder("importer");
   std::ofstream(folder / "moves.lua") << "app.add_importer{name = 'Moves', file_kinds = {'.moves'}, import = function(files)\n"
                                          "   app.edit('import moves', function() app.add_animation('imported', 8) end)\n"
                                          "end}\n";
   std::ofstream(folder / "jump.moves") << "jump";
   editor.plugins().load({folder});
   editor.openFile(folder / "jump.moves");
   const auto& animations = editor.project().spine.animations;
   check(
      std::ranges::any_of(animations, [](const Animation& a) { return (a.name == "imported") && (a.frameCount == 8); }),
      "a script importer reads its kind of file into the project"
   );

   Plugin* moves = editor.plugins().manager().find(folder / "moves.lua");
   editor.plugins().setEnabled(*moves, false);
   check(
      editor.importers().forFile(folder / "jump.moves", true) == nullptr, "a disabled plugin's importer no longer takes its kind of file"
   );
   {
      Editor nextSession(settingsFolder);
      nextSession.openProject(EXAMPLE_PROJECT_FILE);
      nextSession.plugins().load({folder});
      const Plugin* listed = nextSession.plugins().manager().find(folder / "moves.lua");
      check((listed != nullptr) && !listed->isLoaded(), "a plugin turned off stays off in the next session, still listed");
      check(nextSession.importers().forFile(folder / "jump.moves", true) == nullptr, "and its importer stays out of the way");
      nextSession.plugins().setEnabled(*nextSession.plugins().manager().find(folder / "moves.lua"), true);
   }
   Editor thirdSession(settingsFolder);
   thirdSession.openProject(EXAMPLE_PROJECT_FILE);
   thirdSession.plugins().load({folder});
   check(thirdSession.plugins().manager().find(folder / "moves.lua")->isLoaded(), "turning it on again is remembered too");

   editor.plugins().load({TEST_PLUGINS_FOLDER});
   editor.runCommand("Run forever");
   const Plugin* runaway = editor.plugins().manager().plugins().back().get();
   check(runaway->error().find("too long") != std::string::npos, "a script that never ends is stopped and reported");
   check(editor.findCommand("Mirror animation")->isEnabled() == false, "a command of an unloaded script is disabled");
}
#endif
}  // namespace

void testPlugins(const Check& check)
{
   testScriptExporter(check);
   testBrokenScripts(check);
   testNativeAddOns(check);
#ifdef KINETIK_HAS_EDITOR
   testEditorPlugins(check);
#endif
}
