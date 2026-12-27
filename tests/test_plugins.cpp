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
   const auto folder = testTempRoot() / "plugins" / name;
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
      check((frameList != nullptr) && frameList->isLoaded(), "the example scripts load");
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

// Plugin files are found in any case, as importers find pictures: "BONE_COUNT.LUA" is a script.
void testUpperCaseScript(const Check& check)
{
   const auto folder = testFolder("upper_case_script");
   std::filesystem::copy_file(std::filesystem::path(EXAMPLE_PLUGINS_FOLDER) / "bone_count.lua", folder / "BONE_COUNT.LUA");
   PluginManager manager(nullptr);
   manager.loadFolders({folder});
   const Plugin* script = pluginNamed(manager, "BONE_COUNT");
   check((script != nullptr) && script->isLoaded(), "a plugin file named in upper case loads as a script");
}

#ifndef __EMSCRIPTEN__  // a browser page cannot load compiled add-ons
void testNativeAddOns(const Check& check)
{
   {
      NativePlugin addOn(SPRITE_COUNT_ADDON, nullptr);
      check(addOn.load() && (findExporter("sprite_count") != nullptr), "a compiled add-on loads and adds its export format");
      const auto folder = testFolder("sprite_count");
      std::string animation;
      const ExportReport report = exportWith("sprite_count", folder, animation);
      const std::string text = readText(folder / "sprite_count" / (animation + ".txt"));
      check(report.errors.empty() && (text.find(animation + ": ") == 0), "a compiled add-on's exporter writes its file");
   }
   check(findExporter("sprite_count") == nullptr, "an unloaded add-on takes its export format away");

   NativePlugin wrongVersion(WRONG_VERSION_ADDON, nullptr);
   check(
      !wrongVersion.load() && (wrongVersion.error().find("interface") != std::string::npos),
      "an add-on made for another plugin interface is refused"
   );

   NativePlugin rotationCsv(ROTATION_CSV_ADDON, nullptr);
   check(
      rotationCsv.load() && (rotationCsv.commands().size() == 1) && (rotationCsv.importers().size() == 1) &&
         (rotationCsv.panels().size() == 1),
      "a compiled add-on adds a command, an importer and a panel"
   );
}
#endif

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

// The example command keys colours and an event; a script keys images and edits skins and events.
void testScriptSlotEdits(const Check& check, Editor& editor)
{
   // The storm mage has a second picture of her head, with closed eyes.
   editor.openProject(std::filesystem::path(EXAMPLES_FOLDER) / "storm_mage" / "spine" / "storm_mage.kinetik.json");
   editor.plugins().load({EXAMPLE_PLUGINS_FOLDER});
   editor.selectAnimation(0);
   editor.runCommand("Hit flash");
   const Rig& rig = editor.rig();
   const Animation& flashed = *editor.animation();
   const int hit = rig.findEvent("hit");
   check(
      !flashed.colors.empty() && (flashed.colors.begin()->second.front().value.g < 1.0) && (hit >= 0) && flashed.events.contains(hit),
      "a script keys part colours and fires an event"
   );
   editor.undo();
   check(editor.animation()->colors.empty() && (editor.rig().findEvent("hit") < 0), "undo takes the colours and the event back");

   const auto folder = testFolder("slot_edits");
   std::ofstream(folder / "outfit.lua") << "app.add_command{name = 'Outfit', run = function()\n"
                                           "   local animation = 'nap'\n"
                                           "   app.edit('outfit', function()\n"
                                           "      app.add_animation(animation, 8)\n"
                                           "      app.set_image(animation, 'head', 3, 'head_blink')\n"
                                           "      app.set_image(animation, 'head', 5, nil)\n"
                                           "      app.add_skin('sleepy')\n"
                                           "      app.set_skin_image('sleepy', 'head', 'head_blink')\n"
                                           "      app.add_skin('spare')\n"
                                           "      app.remove_skin('spare')\n"
                                           "      app.add_event('step', {int = 2, string = 'left'})\n"
                                           "      app.set_event(animation, 'step', 4)\n"
                                           "   end)\n"
                                           "   local project = app.project()\n"
                                           "   local keys = project.animations[#project.animations].parts.head.image\n"
                                           "   app.log(#project.skins, project.skins[1], #keys, keys[1].image, project.events[#project.events].name)\n"
                                           "end}\n";
   editor.plugins().load({folder});
   editor.runCommand("Outfit");
   const Plugin* outfit = editor.plugins().manager().find(folder / "outfit.lua");
   const int face = editor.rig().findSlot("head");
   const Animation& nap = editor.project().spine.animations.back();
   const Keys<AttachmentName>& images = nap.attachments.at(face);
   check(
      (images.size() == 2) && (images[0].value == "head_blink") && !images[1].value, "a script keys the image a part shows, and hides it"
   );
   const std::optional<int> sleepy = editor.rig().findSkin("sleepy");
   check(
      sleepy && (editor.rig().skins.size() == 1) &&
         (editor.rig().resolveAttachment(face, *editor.rig().slots[face].setupAttachment, *sleepy)->imageName() == "head_blink"),
      "a script adds and removes skins and gives a skin its own image for a part"
   );
   const int step = editor.rig().findEvent("step");
   check(
      (step >= 0) && (nap.events.at(step).front().value.stringValue == "left"),
      "a script adds an event, and its keys start from the event's values"
   );
   check(
      (outfit != nullptr) && outfit->error().empty() && !outfit->messages().empty() &&
         (outfit->messages().back() == "1 sleepy 2 head_blink step"),
      "app.project() reads image keys, skins and events back"
   );
   editor.undo();
   check(
      editor.rig().skins.empty() && (editor.rig().findEvent("step") < 0) && (editor.project().spine.animations.back().name != "nap"),
      "the whole script edit is one undo step"
   );
}

// The example add-on imports rotation keys from a CSV file, reads it again by command, and
// shows what it did in its panel.
void testAddOnInEditor(const Check& check, Editor& editor)
{
   const auto folder = testFolder("addon");
   const std::filesystem::path addOn = folder / std::filesystem::path(ROTATION_CSV_ADDON).filename();
   std::filesystem::copy_file(ROTATION_CSV_ADDON, addOn);
   editor.plugins().load({folder});
   editor.selectAnimation(0);
   const std::string animation = editor.animation()->name;
   std::ofstream(folder / "keys.csv") << "animation,bone,frame,degrees\n" << animation << ",head,1,33\n";
   editor.openFile(folder / "keys.csv");
   const int head = editor.rig().findBone("head");
   const auto rotationAt = [&](int frame)
   {
      const Key<double>* key = findKey(editor.animation()->bones[head].rotate, frame);
      return (key != nullptr) ? key->value : 0.0;
   };
   check(rotationAt(1) == 33.0, "an add-on's importer keys the open project");
   check(editor.nextUndoLabel() == "import rotation csv", "an add-on's change is one undo step with its label");

   std::ofstream(folder / "keys.csv") << animation << ",head,1,44\n" << animation << ",head,2,55\n";
   editor.runCommand("Import rotation CSV again");
   check((rotationAt(1) == 44.0) && (rotationAt(2) == 55.0), "an add-on's command runs from the command palette");

   RecordingUi ui;
   editor.plugins().drawPanel("Rotation CSV", ui);
   check(ui.labels.find("Keys set: 2") != std::string::npos, "an add-on's panel draws its widgets");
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

   testScriptSlotEdits(check, editor);
   testAddOnInEditor(check, editor);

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
   testUpperCaseScript(check);
#ifndef __EMSCRIPTEN__
   testNativeAddOns(check);
#endif
#ifdef KINETIK_HAS_EDITOR
   testEditorPlugins(check);
#endif
}
