#include "agent/agent_tools.h"

#include <algorithm>

#include "agent/agent_arguments.h"
#include "core/cycle_tools.h"
#include "core/retarget.h"
#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/example_gallery.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/spine_runtime_exporter.h"
#include "io/project_settings.h"

// The tool list, and the tools for the project, its animations and the editor's commands. Keys,
// the rig and pictures have files of their own.

namespace
{
constexpr int defaultFrameCount = 12;
constexpr double defaultFramesPerSecond = 12;

// Commands whose name ends like this open a dialog or a file chooser, which no agent can click.
constexpr std::string_view opensDialog = "...";

const char* contextName(CommandContext context)
{
   switch (context)
   {
      case CommandContext::RigMode:
         return "rig mode";
      case CommandContext::Animating:
         return "animating";
      case CommandContext::Everywhere:
         break;
   }
   return "everywhere";
}

const char* matchReasonName(BoneMatchReason reason)
{
   switch (reason)
   {
      case BoneMatchReason::Name:
         return "same name";
      case BoneMatchReason::SimilarName:
         return "name of the same body part and side";
      case BoneMatchReason::Hierarchy:
         return "place in the skeleton and direction";
      case BoneMatchReason::IkTarget:
         return "target of a matched IK chain";
      case BoneMatchReason::Position:
         return "drawn in the same place";
      case BoneMatchReason::Picked:
         return "chosen";
      case BoneMatchReason::None:
         break;
   }
   return "no match: keeps its setup pose";
}

// How the bones of `target` copy the bones of `source`, as agents read it.
Json describeMapping(const Rig& source, const Rig& target, const BoneMapping& mapping)
{
   Json bones = Json::array();
   for (size_t i = 0; i < target.bones.size(); ++i)
   {
      const int sourceBone = mapping.sourceOf[i];
      bones.push_back(
         {{"bone", target.bones[i].name},
          {"copies", (sourceBone >= 0) ? Json(source.bones[static_cast<size_t>(sourceBone)].name) : Json()},
          {"why", matchReasonName(mapping.reasons[i])}}
      );
   }
   return {{"mirrored", mapping.isMirrored}, {"bones", bones}};
}

bool canAgentRun(const Command& command)
{
   return !command.name.ends_with(opensDialog);
}

// What the editor reported last, and what Undo would take back now.
std::string editorReport(Editor& editor)
{
   std::string report = editor.statusMessage();
   if (editor.canUndo())
   {
      report += (report.empty() ? "" : "\n") + std::string("Undo would take back: ") + editor.nextUndoLabel();
   }
   return report.empty() ? std::string("Done.") : report;
}

// The bone `bone` copies with a transform constraint, or null.
Json copiedBone(const Rig& rig, int bone)
{
   const int constraint = rig.transformConstraintContaining(bone);
   return (constraint >= 0) ? Json(rig.bones[rig.transformConstraints[constraint].target].name) : Json();
}

Json describeBones(const Rig& rig)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   Json bones = Json::array();
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const BoneData& bone = rig.bones[i];
      const int index = static_cast<int>(i);
      const Vec2 origin = world.origin(index);
      const Vec2 tip = world.tip(index, bone.length);
      bones.push_back(
         {{"name", bone.name},
          {"parent", (bone.parent >= 0) ? Json(rig.bones[bone.parent].name) : Json()},
          {"position", readablePoint(bone.position)},
          {"rotation", readable(bone.rotation)},
          {"scale", readablePoint(bone.scale)},
          {"shear", readablePoint(bone.shear)},
          {"length", readable(bone.length)},
          {"pivot_in_rig", readablePoint(origin)},
          {"tip_in_rig", readablePoint(tip)},
          {"hand_or_foot", limbEndConstraint(rig, index) >= 0},
          {"ik_target", rig.isIkTarget(index)},
          {"copies", copiedBone(rig, index)}}
      );
   }
   return bones;
}

Json describeParts(const Rig& rig)
{
   Json parts = Json::array();
   for (size_t i = 0; i < rig.slots.size(); ++i)
   {
      const SlotData& slot = rig.slots[i];
      Json sequences = Json::object();
      for (const RegionAttachment& attachment : slot.attachments)
      {
         if (attachment.sequence)
         {
            sequences[attachment.name] = attachment.sequence->count;  // images it plays
         }
      }
      Json part{
         {"name", slot.name},
         {"bone", rig.bones[slot.bone].name},
         {"shows", slot.setupAttachment ? Json(*slot.setupAttachment) : Json()},
         {"pictures", rig.attachmentNames(static_cast<int>(i))}
      };
      if (!sequences.empty())
      {
         part["image_counts"] = sequences;
      }
      parts.push_back(part);
   }
   return parts;
}

Json describeIk(const Rig& rig)
{
   Json constraints = Json::array();
   for (const IkConstraintData& ik : rig.ikConstraints)
   {
      Json bones = Json::array();
      for (int bone : ik.bones)
      {
         bones.push_back(rig.bones[bone].name);
      }
      constraints.push_back(
         {{"name", ik.name},
          {"bones", bones},
          {"target", rig.bones[ik.target].name},
          {"mix", ik.setup.mix},
          {"softness", ik.setup.softness},
          {"bend_positive", ik.setup.bendPositive},
          {"stretch", ik.setup.stretch},
          {"compress", ik.setup.compress}}
      );
   }
   return constraints;
}

Json describeAnimation(const Animation& animation)
{
   return {
      {"name", animation.name},
      {"frames", animation.frameCount},
      {"fps", readable(framesPerSecond(animation.frameMilliseconds))},
      {"playback", loopModeName(animation.loopMode)},
      {"faces_right", animation.facesRight}
   };
}

Json describeProject(Editor& editor)
{
   Project& project = openProject(editor);
   const Rig& rig = project.spine.rig;
   Json animations = Json::array();
   for (const Animation& animation : project.spine.animations)
   {
      animations.push_back(describeAnimation(animation));
   }
   Json skins = Json::array({defaultSkinName});
   for (const Skin& skin : rig.skins)
   {
      skins.push_back(skin.name);
   }
   Json events = Json::array();
   Json eventSounds = Json::object();
   for (const EventData& event : rig.events)
   {
      events.push_back(event.name);
      if (!event.audio.empty())
      {
         eventSounds[event.name] = event.audio;
      }
   }
   const Animation* shown = editor.animation();
   const CellLayout cell = editor.cell();
   return {
      {"project_file", project.projectFile().string()},
      {"skeleton_file", project.skeletonFile().string()},
      {"rig_mode", editor.isRigMode()},
      {"showing", {{"animation", shown ? Json(shown->name) : Json()}, {"frame", editor.frame()}}},
      {"pixel_scale", project.settings.pixel.scale},
      {"cell", {{"width", cell.width}, {"height", cell.height}, {"origin", {cell.origin.x, cell.origin.y}}}},
      {"animations", animations},
      {"skins", skins},
      {"bones", describeBones(rig)},
      {"parts_back_to_front", describeParts(rig)},
      {"ik", describeIk(rig)},
      {"events", events},
      {"event_sounds", eventSounds}
   };
}

// Opening or starting a character drops the open one; the artist's unsaved work only on request.
void checkUnsavedWorkMayGo(const Editor& editor, const Json& arguments)
{
   if (editor.hasUnsavedChanges() && !arguments.value("discard_changes", false))
   {
      throw ToolError("the open character has unsaved changes: save_project first, or pass discard_changes: true to drop them");
   }
}

Json discardChangesProperty()
{
   return booleanProperty("Optional: true drops unsaved changes of the open character");
}

// Switches to where the command works (Rig mode or animating) and picks what it acts on.
void prepareCommand(Editor& editor, const Command& command, const Json& arguments)
{
   const bool needsRigMode = command.context == CommandContext::RigMode;
   const bool needsAnimating = command.context == CommandContext::Animating;
   if ((needsRigMode && !editor.isRigMode()) || (needsAnimating && editor.isRigMode()))
   {
      editor.toggleRigMode();
   }
   if (arguments.contains("animation"))
   {
      if (needsRigMode)
      {
         throw ToolError("'" + command.name + "' works in Rig mode, on the setup pose; leave out the animation");
      }
      editor.selectAnimation(animationNamed(editor.project(), arguments["animation"].get<std::string>()));
   }
   if (arguments.contains("frame"))
   {
      editor.setFrame(arguments["frame"].get<int>());
   }
   if (arguments.contains("bone"))
   {
      editor.selectBone(boneNamed(editor.rig(), arguments["bone"].get<std::string>()));
   }
   if (arguments.contains("part"))
   {
      editor.selectPart(partNamed(editor.rig(), arguments["part"].get<std::string>()));
   }
}
}  // namespace

Json textResult(const std::string& text)
{
   return {{"content", Json::array({{{"type", "text"}, {"text", text}}})}, {"isError", false}};
}

Json errorResult(const std::string& message)
{
   return {{"content", Json::array({{{"type", "text"}, {"text", message}}})}, {"isError", true}};
}

AgentTools::AgentTools(Editor& editor) : _editor(editor)
{
   addProjectTools();
   addAnimationTools();
   addKeyTools();
   addRigTools();
   addMaskTools();
   addSliderTools();
   addCommandTools();
   addLookTools();
   addMotionTools();
}

void AgentTools::add(ToolInfo info, Run run)
{
   _tools.push_back({std::move(info), std::move(run)});
}

Json AgentTools::describeTools()
{
   Json tools = Json::array();
   for (const Tool& tool : _tools)
   {
      tools.push_back({{"name", tool.info.name}, {"description", tool.info.description}, {"inputSchema", tool.info.inputSchema}});
   }
   return tools;
}

Json AgentTools::callTool(const std::string& name, const Json& arguments)
{
   const auto tool = std::ranges::find(_tools, name, [](const Tool& t) { return t.info.name; });
   if (tool == _tools.end())
   {
      return errorResult("no tool " + name);
   }
   try
   {
      return tool->run(arguments.is_object() ? arguments : Json::object());
   }
   catch (const ToolError& error)
   {
      return errorResult(error.what());
   }
   catch (const Json::exception& error)
   {
      return errorResult(std::string("the arguments do not fit: ") + error.what());
   }
}

void AgentTools::addProjectTools()
{
   add(
      {"new_character",
       "Starts an empty character and saves it at once as a Spine skeleton (.json) with its project file and images folder "
       "next to it. Then add part images with add_parts.",
       objectSchema(
          {{"path", stringProperty("Where to save the skeleton, e.g. C:/art/hero.json")}, {"discard_changes", discardChangesProperty()}},
          {"path"}
       )},
      [this](const Json& arguments)
      {
         checkUnsavedWorkMayGo(_editor, arguments);
         _editor.newCharacter();
         _editor.saveCharacterAs(arguments.at("path").get<std::string>());
         return textResult(editorReport(_editor));
      }
   );
   add(
      {"open_project",
       "Opens a character: a .kinetik.json project or a Spine skeleton (.json, or binary .skel).",
       objectSchema({{"path", stringProperty("The file to open")}, {"discard_changes", discardChangesProperty()}}, {"path"})},
      [this](const Json& arguments)
      {
         checkUnsavedWorkMayGo(_editor, arguments);
         const uint64_t before = _editor.revision();
         _editor.openProject(arguments.at("path").get<std::string>());
         if (_editor.revision() == before)
         {
            throw ToolError(_editor.statusMessage());
         }
         return textResult(describeProject(_editor).dump(1));
      }
   );
   add(
      {"list_examples",
       "The sample characters that ship with Kinetik, rigged and animated, to start from or to learn from. Open one with "
       "open_example.",
       objectSchema(Json::object())},
      [this](const Json&)
      {
         Json examples = Json::array();
         for (const Example& example : _editor.examples())
         {
            examples.push_back({{"name", example.name}, {"title", exampleTitle(example)}, {"project_file", example.projectFile.string()}});
         }
         return textResult(examples.dump(1));
      }
   );
   add(
      {"open_example",
       "Copies a sample character (see list_examples) with all its files into a new folder and opens the copy, so saving "
       "never changes the example.",
       objectSchema(
          {{"name", stringProperty("The example's name, e.g. storm_mage")},
           {"folder", stringProperty("A new or empty folder for the copy, e.g. C:/art/my_mage")},
           {"discard_changes", discardChangesProperty()}},
          {"name", "folder"}
       )},
      [this](const Json& arguments)
      {
         checkUnsavedWorkMayGo(_editor, arguments);
         const std::string name = arguments.at("name").get<std::string>();
         const auto example = std::ranges::find(_editor.examples(), name, &Example::name);
         if (example == _editor.examples().end())
         {
            throw ToolError("no example " + name + "; list_examples names them");
         }
         const auto copied = copyExample(*example, arguments.at("folder").get<std::string>());
         if (!copied)
         {
            throw ToolError(copied.error());
         }
         _editor.openProject(*copied);
         return textResult(describeProject(_editor).dump(1));
      }
   );
   add(
      {"save_project",
       "Saves the character. With a path, saves it there as a new Spine skeleton and goes on with that copy: a .skel path "
       "saves Spine's binary format, any other path JSON.",
       objectSchema({{"path", stringProperty("Optional: save as this skeleton file instead")}})},
      [this](const Json& arguments)
      {
         openProject(_editor);
         if (_editor.needsSaveLocation() && !arguments.contains("path"))
         {
            throw ToolError("the open character has no place on disk yet: pass a path");
         }
         if (arguments.contains("path"))
         {
            _editor.saveCharacterAs(arguments["path"].get<std::string>());
         }
         else
         {
            _editor.saveProject();
         }
         return textResult(editorReport(_editor));
      }
   );
   add(
      {"describe_project",
       std::string("The open character: its files, animations, skins, bones (with pivot and tip in rig space), parts in draw "
                   "order, IK constraints (hands and feet) and events, and what the editor shows. "
       ) + rigSpaceNote,
       objectSchema(Json::object())},
      [this](const Json&) { return textResult(describeProject(_editor).dump(1)); }
   );

   std::string formats;
   for (const auto& exporter : exporters())
   {
      formats += std::string(formats.empty() ? "" : ", ") + std::string(exporter->id()) + " (" + std::string(exporter->label()) + ")";
   }
   add(
      {"export",
       "Writes the export files, like the editor's Export and kinetik_cli export. Formats: " + formats +
          ". Without formats, the ones chosen in the project's export settings.",
       objectSchema(
          {{"formats", stringListProperty("Optional: the format ids to write")},
           {"animations", stringListProperty("Optional: only these animations")},
           {"skin", stringProperty("Optional: only this skin")},
           {"folder", stringProperty("Optional: the folder to write into, else the project's export folder")},
           {"spine_version", stringProperty("Optional: the Spine runtime version the game uses for the spine format: 4.3, 4.2 or 4.1")},
           {"video_seconds",
            numberProperty("Optional: for the video format, loop each animation until its video lasts this many seconds; 0 plays it once")}}
       )},
      [this, formats](const Json& arguments)
      {
         Project project = openProject(_editor);
         if (arguments.contains("formats"))
         {
            if (const auto unknown = chooseOnlyFormats(project.settings.exports, arguments["formats"].get<std::vector<std::string>>()))
            {
               throw ToolError("no export format " + *unknown + "; there are: " + formats);
            }
         }
         if (arguments.contains("folder"))
         {
            project.settings.exports.folder = arguments["folder"].get<std::string>();
         }
         if (arguments.contains("spine_version"))
         {
            const std::string version = arguments["spine_version"].get<std::string>();
            if (std::ranges::find(runtimeSpineVersions(), version) == runtimeSpineVersions().end())
            {
               throw ToolError("no Spine version " + version + "; there are 4.3, 4.2 and 4.1");
            }
            project.settings.exports.spineVersion = version;
         }
         if (arguments.contains("video_seconds"))
         {
            const double seconds = arguments["video_seconds"].get<double>();
            if (seconds < 0)
            {
               throw ToolError("video_seconds cannot be negative; 0 plays each animation once");
            }
            project.settings.exports.videoSeconds = seconds;
         }
         std::vector<const Animation*> animations;
         for (const Json& name : arguments.value("animations", Json::array()))
         {
            animations.push_back(&project.spine.animations[animationNamed(project, name.get<std::string>())]);
         }
         if (animations.empty())
         {
            for (const Animation& animation : project.spine.animations)
            {
               animations.push_back(&animation);
            }
         }
         const std::vector<int> skins = arguments.contains("skin")
                                           ? std::vector<int>{skinNamed(project.spine.rig, arguments["skin"].get<std::string>())}
                                           : skinsToExport(project, _editor.shownSkin());
         const ExportReport report = exportAnimations(project, animations, skins);
         std::string text = "Wrote " + std::to_string(report.written.size()) + " files.";
         for (const auto& file : report.written)
         {
            text += "\n" + file.string();
         }
         for (const std::string& note : report.notes)
         {
            text += "\n" + note;
         }
         if (!report.errors.empty())
         {
            throw ToolError(text + "\nErrors:\n" + report.errors.front());
         }
         return textResult(text);
      }
   );
}

void AgentTools::addAnimationTools()
{
   add(
      {"new_animation",
       "Adds an animation that starts in the setup pose and loops back to it, and shows it. Set keys with set_keys.",
       objectSchema(
          {{"name", stringProperty("Its name, e.g. walk")},
           {"frames", integerProperty("Frames in one cycle (default 12)")},
           {"fps", numberProperty("Frames per second (default 12)")},
           {"playback", stringProperty("loop (default), pingpong or once")}},
          {"name"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const std::string name = arguments.at("name").get<std::string>();
         if (project.spine.animations.end() != std::ranges::find(project.spine.animations, name, &Animation::name))
         {
            throw ToolError("there is an animation " + name + " already");
         }
         const int frames = arguments.value("frames", defaultFrameCount);
         if (frames < 1)
         {
            throw ToolError("an animation needs at least one frame");
         }
         _editor.edit(
            "new animation",
            [&]
            {
               Animation cycle = newCycle(name, frames, frameMillisecondsAt(arguments.value("fps", defaultFramesPerSecond)));
               cycle.loopMode = loopModeFromName(arguments.value("playback", "loop"));
               keyPose(project.spine.rig, cycle, 0, setupPose(project.spine.rig), KeyScope::Everything);
               closeLoop(project.spine.rig, cycle);
               project.spine.animations.push_back(cycle);
            }
         );
         _editor.selectAnimation(static_cast<int>(project.spine.animations.size()) - 1);
         return textResult(describeAnimation(project.spine.animations.back()).dump());
      }
   );
   add(
      {"change_animation",
       "Renames an animation or changes its speed or playback.",
       objectSchema(
          {{"animation", stringProperty("The animation to change")},
           {"name", stringProperty("Optional: its new name")},
           {"fps", numberProperty("Optional: frames per second")},
           {"playback", stringProperty("Optional: loop, pingpong or once")}},
          {"animation"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const int index = animationNamed(project, arguments.at("animation").get<std::string>());
         _editor.edit(
            "change animation",
            [&]
            {
               Animation& animation = project.spine.animations[index];
               animation.name = arguments.value("name", animation.name);
               if (arguments.contains("fps"))
               {
                  animation.frameMilliseconds = frameMillisecondsAt(arguments["fps"].get<double>());
               }
               if (arguments.contains("playback"))
               {
                  animation.loopMode = loopModeFromName(arguments["playback"].get<std::string>());
               }
            }
         );
         return textResult(describeAnimation(project.spine.animations[index]).dump());
      }
   );
   add(
      {"delete_animation",
       "Deletes an animation (undo brings it back).",
       objectSchema({{"animation", stringProperty("Its name")}}, {"animation"})},
      [this](const Json& arguments)
      {
         _editor.deleteAnimation(animationNamed(openProject(_editor), arguments.at("animation").get<std::string>()));
         return textResult(editorReport(_editor));
      }
   );
   add(
      {"copy_animations",
       "Copies animations of another character (a .kinetik.json project or a Spine .json skeleton) onto the open one, fitted "
       "to its proportions, like the editor's Copy animations. Bones are matched by name, by where they are drawn and by their "
       "place in the skeleton; a character drawn facing the other way gets mirrored motions. Answers how each bone matched and "
       "what was skipped. Copies replace animations of the same name; undo takes them back.",
       objectSchema(
          {{"from", stringProperty("The other character's file")},
           {"animations", stringListProperty("Optional: only these of its animations, else all")},
           {"mirrored", booleanProperty("Optional: mirror the motions (true) or not (false), else read from the drawings")},
           {"matches",
            {{"type", "object"},
             {"additionalProperties", {{"type", "string"}}},
             {"description", "Optional: fixes for the matching, {\"bone of this character\": \"bone of the other\"}; an empty name for none"
             }}},
           {"preview", booleanProperty("Optional: only answer how the bones match, change nothing")}},
          {"from"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const std::string from = arguments.at("from").get<std::string>();
         const auto source = Project::open(from);
         if (!source)
         {
            throw ToolError("could not open " + from + ": " + source.error());
         }
         const Rig& sourceRig = source->spine.rig;
         const std::optional<bool> isMirrored =
            arguments.contains("mirrored") ? std::optional<bool>(arguments["mirrored"].get<bool>()) : std::nullopt;
         BoneMapping mapping = matchBones(sourceRig, project.spine.rig, isMirrored);
         for (const auto& [bone, sourceBone] : arguments.value("matches", Json::object()).items())
         {
            const std::string sourceName = sourceBone.get<std::string>();
            mapping.pick(boneNamed(project.spine.rig, bone), sourceName.empty() ? -1 : boneNamed(sourceRig, sourceName));
         }
         std::vector<Animation> chosen;
         for (const Json& name : arguments.value("animations", Json::array()))
         {
            chosen.push_back(source->spine.animations[static_cast<size_t>(animationNamed(*source, name.get<std::string>()))]);
         }
         if (!arguments.contains("animations"))
         {
            chosen = source->spine.animations;
         }
         Json answer = describeMapping(sourceRig, project.spine.rig, mapping);
         RetargetResult result = retargetAnimations(sourceRig, chosen, project.spine.rig, mapping);
         answer["notes"] = result.notes;
         if (arguments.value("preview", false))
         {
            return textResult(answer.dump(1));
         }
         Json copied = Json::array();
         for (const Animation& animation : result.animations)
         {
            copied.push_back(animation.name);
         }
         project.adoptSounds(*source, result.newEvents);
         _editor.edit("copy animations", [&] { applyRetarget(project.spine.rig, project.spine.animations, std::move(result)); });
         answer["copied"] = copied;
         return textResult(answer.dump(1));
      }
   );
}

void AgentTools::addCommandTools()
{
   add(
      {"list_commands",
       "The editor's commands, as its command palette lists them: name, shortcut, where it works and whether it can run now. "
       "Run one with run_command. Commands that open a dialog are left out; the other tools cover those.",
       objectSchema(Json::object())},
      [this](const Json&)
      {
         Json commands = Json::array();
         for (const Command& command : _editor.commands())
         {
            if (canAgentRun(command))
            {
               commands.push_back(
                  {{"name", command.name},
                   {"shortcut", command.shortcutLabel},
                   {"works", contextName(command.context)},
                   {"enabled_now", command.isEnabled()}}
               );
            }
         }
         return textResult(commands.dump(1));
      }
   );
   add(
      {"run_command",
       "Runs one of the editor's commands by its name (see list_commands), as if the artist picked it in the command palette. "
       "It acts on what is picked: give the animation, frame, bone or part to pick first. Rig mode is switched on or off "
       "as the command needs.",
       objectSchema(
          {{"name", stringProperty("The command's name, exactly as list_commands gives it")},
           {"animation", stringProperty("Optional: show this animation first")},
           {"frame", integerProperty("Optional: go to this frame first")},
           {"bone", stringProperty("Optional: pick this bone first")},
           {"part", stringProperty("Optional: pick this part first (Rig mode)")}},
          {"name"}
       )},
      [this](const Json& arguments)
      {
         const std::string name = arguments.at("name").get<std::string>();
         const Command* command = _editor.findCommand(name);
         if ((command == nullptr) || !canAgentRun(*command))
         {
            throw ToolError("no command '" + name + "' an agent can run; list_commands lists them");
         }
         if (_editor.hasProject())
         {
            prepareCommand(_editor, *command, arguments);
         }
         if (!command->isEnabled())
         {
            throw ToolError("'" + name + "' cannot run now; check what is picked, or open a character first");
         }
         _editor.showStatus("");
         command->run();
         return textResult(editorReport(_editor));
      }
   );
   add(
      {"undo", "Takes back the last change, like Ctrl+Z in the editor.", objectSchema(Json::object())},
      [this](const Json&)
      {
         if (!_editor.canUndo())
         {
            throw ToolError("there is nothing to undo");
         }
         _editor.undo();
         return textResult(editorReport(_editor));
      }
   );
   add(
      {"redo", "Does the last undone change again.", objectSchema(Json::object())},
      [this](const Json&)
      {
         if (!_editor.canRedo())
         {
            throw ToolError("there is nothing to redo");
         }
         _editor.redo();
         return textResult(editorReport(_editor));
      }
   );
}
