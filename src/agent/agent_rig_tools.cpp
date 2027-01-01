#include <filesystem>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/mesh_weights.h"
#include "core/path_edits.h"
#include "core/rig_building.h"
#include "core/transform_constraint_edits.h"
#include "editor/editor.h"
#include "io/utf8_path.h"

// Building the character as Rig mode does: parts from images, pivots, bones and what hangs on
// what. Every change works on the setup pose and is one undo step.

namespace
{
// Rig changes show in Rig mode, as when the artist makes them.
Project& projectInRigMode(Editor& editor)
{
   Project& project = openProject(editor);
   if (!editor.isRigMode())
   {
      editor.toggleRigMode();
   }
   return project;
}

Json describeBone(const Rig& rig, int bone)
{
   const WorldPose world = setupWorldWithoutIk(rig);
   const Vec2 pivot = world.origin(bone);
   const Vec2 tip = world.tip(bone, rig.bones[bone].length);
   const int parent = rig.bones[bone].parent;
   return {
      {"bone", rig.bones[bone].name},
      {"parent", (parent >= 0) ? Json(rig.bones[parent].name) : Json()},
      {"pivot_in_rig", readablePoint(pivot)},
      {"tip_in_rig", readablePoint(tip)}
   };
}

// Runs a change of one bone's placement as one undo step; IK targets follow their chains.
Json placeBone(Editor& editor, const std::string& label, const Json& arguments, const std::function<void(Rig&, int)>& change)
{
   Project& project = projectInRigMode(editor);
   const int bone = boneNamed(project.spine.rig, arguments.at("bone").get<std::string>());
   editor.editRig(
      label,
      [&]
      {
         const Rig before = project.spine.rig;
         change(project.spine.rig, bone);
         fitIkTargetsToChains(project.spine.rig, before);
      }
   );
   return textResult(describeBone(project.spine.rig, bone).dump());
}

Json transformModeNames()
{
   Json names = Json::array();
   for (TransformMode mode : allTransformModes)
   {
      names.push_back(transformModeName(mode));
   }
   return names;
}

Json boneAndPoint(const char* pointName, const std::string& pointDescription)
{
   return objectSchema(
      {{"bone", stringProperty("The bone; a part's own bone has the part's name")}, {pointName, pointProperty(pointDescription)}},
      {"bone", pointName}
   );
}
// Picks the part in Rig mode and gives its mesh; a part that does not bend is an error.
const Mesh& pickedMeshOf(Editor& editor, const std::string& part)
{
   editor.selectPart(partNamed(projectInRigMode(editor).spine.rig, part));
   const RegionAttachment* picture = editor.pickedPicture();
   if ((picture == nullptr) || !picture->mesh)
   {
      throw ToolError("The part does not bend; make it bend with set_mesh first");
   }
   return *picture->mesh;
}
}  // namespace

void AgentTools::addRigTools()
{
   add(
      {"show_skin", "Switches the skin shown in the editor.", objectSchema({{"skin", stringProperty("Skin name")}}, {"skin"})},
      [this](const Json& args)
      {
         const auto name = args.at("skin").get<std::string>();
         _editor.showSkin(skinNamed(openProject(_editor).spine.rig, name));
         return textResult("Showing " + name);
      }
   );
   add(
      {"set_event_sound",
       "Gives an event a sound: it plays in the editor on every frame with that event, shows in the timeline and is in exported "
       "videos. The file is copied into the character's sounds folder on save. Volume and balance go with the event's keys (set_keys).",
       objectSchema(
          {{"event", stringProperty("Event name; set_keys adds events")},
           {"file", stringProperty("A WAV, OGG or MP3 file; leave out to take the event's sound away")}},
          {"event"}
       )},
      [this](const Json& args)
      {
         const auto event = args.at("event").get<std::string>();
         if (openProject(_editor).spine.rig.findEvent(event) < 0)
         {
            throw ToolError("there is no event " + event);
         }
         if (!args.contains("file"))
         {
            _editor.setEventSound(event, "");
            return textResult(event + " has no sound");
         }
         const auto sound = _editor.takeInSound(utf8Path(args["file"].get<std::string>()));
         if (!sound)
         {
            throw ToolError(sound.error());
         }
         _editor.setEventSound(event, *sound);
         return textResult(event + " plays " + *sound);
      }
   );
   add(
      {"set_mesh",
       "Makes a part bend or removes its mesh. Linked pictures edit their shared mesh.",
       objectSchema({{"part", stringProperty("Part name")}, {"bend", booleanProperty("True for mesh, false for rigid")}}, {"part", "bend"})
      },
      [this](const Json& args)
      {
         const bool bend = args.at("bend").get<bool>();
         _editor.selectPart(partNamed(projectInRigMode(_editor).spine.rig, args.at("part").get<std::string>()));
         const auto* picture = _editor.pickedPicture();
         if (!picture || (bend && !_editor.canPickedPartBend()))
         {
            throw ToolError("The part needs a visible picture with loaded artwork");
         }
         if (picture->mesh.has_value() != bend)
         {
            if (bend)
            {
               _editor.makePickedPartBend();
            }
            else
            {
               _editor.makePickedPartRigid();
            }
         }
         return textResult(bend ? "Mesh enabled" : "Part is rigid");
      }
   );
   add(
      {"set_mesh_bones",
       "Chooses the bones a bending part's mesh follows. An added bone starts with weight 0; a removed bone's share "
       "goes to the mesh's other bones. Returns the bones it follows.",
       objectSchema(
          {{"part", stringProperty("Part name")},
           {"add", stringListProperty("Optional: bones to follow too")},
           {"remove", stringListProperty("Optional: bones to stop following")}},
          {"part"}
       )},
      [this](const Json& args)
      {
         pickedMeshOf(_editor, args.at("part").get<std::string>());
         for (const Json& name : args.value("add", Json::array()))
         {
            _editor.bindBoneToPickedMesh(boneNamed(_editor.rig(), name.get<std::string>()));
         }
         for (const Json& name : args.value("remove", Json::array()))
         {
            _editor.unbindBoneFromPickedMesh(boneNamed(_editor.rig(), name.get<std::string>()));
         }
         Json names = Json::array();
         for (int bone : boundBones(*_editor.pickedPicture()->mesh))
         {
            names.push_back(_editor.rig().bones[bone].name);
         }
         return textResult("Follows: " + names.dump());
      }
   );
   add(
      {"set_mesh_weight",
       "Sets how strongly mesh points of a bending part follow one of its bones (0 to 1); its other bones share the rest. "
       "The points keep their place.",
       objectSchema(
          {{"part", stringProperty("Part name")},
           {"bone", stringProperty("One of the bones the mesh follows")},
           {"weight", numberProperty("0 to 1")},
           {"points",
            {{"type", "array"}, {"items", {{"type", "integer"}}}, {"description", "Optional: point indices; all points if left out"}}}},
          {"part", "bone", "weight"}
       )},
      [this](const Json& args)
      {
         const Mesh& mesh = pickedMeshOf(_editor, args.at("part").get<std::string>());
         const int bone = boneNamed(_editor.rig(), args.at("bone").get<std::string>());
         const std::vector<int> bound = boundBones(mesh);
         if (std::ranges::find(bound, bone) == bound.end())
         {
            throw ToolError("The mesh does not follow that bone; add it with set_mesh_bones first");
         }
         std::vector<int> points = args.value("points", std::vector<int>{});
         if (points.empty())
         {
            for (int point = 0; point < mesh.pointCount(); ++point)
            {
               points.push_back(point);
            }
         }
         _editor.setWeightOnPickedMesh(points, bone, args.at("weight").get<double>());
         return textResult("Weight set on " + std::to_string(points.size()) + " points");
      }
   );
   add(
      {"add_path",
       "Draws an open path of straight segments in setup rig space. Returns its slot name.",
       objectSchema(
          {{"parent", stringProperty("Parent bone")},
           {"points", {{"type", "array"}, {"items", pointProperty("Rig point")}, {"minItems", 2}}}},
          {"parent", "points"}
       )},
      [this](const Json& args)
      {
         Project& project = projectInRigMode(_editor);
         const int parent = boneNamed(project.spine.rig, args.at("parent").get<std::string>());
         const auto& input = args.at("points");
         if (!input.is_array() || input.size() < 2)
         {
            throw ToolError("Give at least two points");
         }
         std::vector<PathPointPlacement> points;
         for (const auto& value : input)
         {
            const Vec2 p = pointFrom(value);
            points.push_back({p, p, p});
         }
         int slot = -1;
         _editor.editRig("add path", [&] { slot = addPath(project, parent, points, false); });
         _editor.selectPath(slot);
         return textResult(project.spine.rig.slots.at(slot).name);
      }
   );
   add(
      {"follow_path",
       "Makes a chain of bones follow a path.",
       objectSchema({{"bone", stringProperty("First bone")}, {"path", stringProperty("Path slot name")}}, {"bone", "path"})},
      [this](const Json& args)
      {
         const Rig& rig = projectInRigMode(_editor).spine.rig;
         const int bone = boneNamed(rig, args.at("bone").get<std::string>());
         const int slot = partNamed(rig, args.at("path").get<std::string>());
         if (!isPathSlot(rig, slot) || chainFrom(rig, bone, slot).empty())
         {
            throw ToolError("Choose a path and a bone that does not carry it");
         }
         _editor.selectBone(bone);
         _editor.selectPath(slot);
         _editor.followPathWithSelectedChain();
         return textResult("Chain follows " + rig.slots[slot].name);
      }
   );
   add(
      {"add_parts",
       std::string("Adds PNG images (or the PNGs in folders) as parts, each on a bone of its own, laid out around a point. "
                   "Then place each part's pivot (set_pivot) and hang it on the part it belongs to (hang_on). "
       ) + rigSpaceNote,
       objectSchema(
          {{"images", stringListProperty("PNG files or folders of them")},
           {"at", pointProperty("Optional: where in rig space; default the middle of the stage")}},
          {"images"}
       )},
      [this](const Json& arguments)
      {
         Project& project = projectInRigMode(_editor);
         std::vector<std::filesystem::path> files;
         for (const Json& image : arguments.at("images"))
         {
            files.emplace_back(image.get<std::string>());
         }
         const size_t partsBefore = project.spine.rig.slots.size();
         _editor.addParts(files, arguments.contains("at") ? pointFrom(arguments["at"]) : _editor.stageMiddle());
         const Rig& rig = project.spine.rig;
         if (rig.slots.size() == partsBefore)
         {
            throw ToolError(_editor.statusMessage());
         }
         Json added = Json::array();
         for (size_t slot = partsBefore; slot < rig.slots.size(); ++slot)
         {
            added.push_back(describeBone(rig, rig.slots[slot].bone));
         }
         return textResult(added.dump(1));
      }
   );
   add(
      {"set_pivot",
       std::string("Moves the point a bone turns around (its joint), like dragging a part's dot in Rig mode. The part stays where "
                   "it is. A part's bone that was not turned by hand runs from the joint straight through its picture: up from a "
                   "neck, down from a shoulder. "
       ) + rigSpaceNote,
       boneAndPoint("at", "The pivot in rig space")},
      [this](const Json& arguments)
      { return placeBone(_editor, "move joint", arguments, [&](Rig& rig, int bone) { movePivot(rig, bone, pointFrom(arguments["at"])); }); }
   );
   add(
      {"move_bone",
       "Moves a part, or a bone, with everything on it, so its pivot lands on a point in rig space.",
       boneAndPoint("to", "Where its pivot goes, in rig space")},
      [this](const Json& arguments)
      { return placeBone(_editor, "move part", arguments, [&](Rig& rig, int bone) { moveBone(rig, bone, pointFrom(arguments["to"])); }); }
   );
   add(
      {"aim_bone",
       "Turns a bone towards a point and makes it reach there, without moving its pictures or child bones: an upper arm "
       "should point at the elbow, a forearm at the wrist.",
       boneAndPoint("tip", "Where the bone's tip goes, in rig space")},
      [this](const Json& arguments)
      { return placeBone(_editor, "turn bone", arguments, [&](Rig& rig, int bone) { aimBone(rig, bone, pointFrom(arguments["tip"])); }); }
   );
   add(
      {"hang_on",
       "Hangs a bone (and its part) on another, like dropping a part onto the one it belongs to in Rig mode: nothing moves, "
       "and the part hung on turns its bone towards the joint that continues it (an upper arm towards the elbow, a torso "
       "towards the neck; a shoulder beside the torso leaves it as it is). A hand or foot needs two parts above it; "
       "then run_command 'Hand or foot: set up IK for the selected part' with the part makes it a hand or foot.",
       objectSchema(
          {{"bone", stringProperty("The bone or part to hang")}, {"on", stringProperty("The bone or part it hangs on")}}, {"bone", "on"}
       )},
      [this](const Json& arguments)
      {
         Project& project = projectInRigMode(_editor);
         Rig& rig = project.spine.rig;
         const std::string name = arguments.at("bone").get<std::string>();
         const int bone = boneNamed(rig, name);
         const int parent = boneNamed(rig, arguments.at("on").get<std::string>());
         if ((bone == parent) || rig.isDescendant(parent, bone))
         {
            throw ToolError(arguments["on"].get<std::string>() + " hangs on " + name + " itself");
         }
         _editor.editRig("hang " + name, [&] { hangOn(project, bone, parent); });
         return textResult(describeBone(rig, rig.findBone(name)).dump());
      }
   );
   add(
      {"add_bone",
       std::string("Adds a bone without a picture from one point to another, under a parent bone, like the Bone tool. ") + rigSpaceNote,
       objectSchema(
          {{"parent", stringProperty("The bone it hangs on")},
           {"from", pointProperty("Its pivot in rig space")},
           {"to", pointProperty("Its tip in rig space")},
           {"name", stringProperty("Optional: its name")}},
          {"parent", "from", "to"}
       )},
      [this](const Json& arguments)
      {
         Project& project = projectInRigMode(_editor);
         const int parent = boneNamed(project.spine.rig, arguments.at("parent").get<std::string>());
         const std::string name = arguments.value("name", "");
         if (!name.empty() && (project.spine.rig.findBone(name) >= 0))
         {
            throw ToolError("there is a bone " + name + " already");
         }
         int added = -1;
         _editor.editRig(
            "draw bone",
            [&]
            {
               added = addBone(project, parent, pointFrom(arguments.at("from")), pointFrom(arguments.at("to")));
               if (!name.empty())
               {
                  renameBone(project.spine.rig, added, name);
               }
            }
         );
         return textResult(describeBone(project.spine.rig, added).dump());
      }
   );
   add(
      {"set_bone_inherit",
       "Sets what a bone takes from its parent besides the position, as Spine's inherit (transform) mode: normal (everything), "
       "onlyTranslation, noRotationOrReflection, noScale (e.g. a boot under a squashed shin) or noScaleOrReflection.",
       objectSchema(
          {{"bone", stringProperty("The bone")}, {"inherit", {{"type", "string"}, {"enum", transformModeNames()}}}}, {"bone", "inherit"}
       )},
      [this](const Json& arguments)
      {
         const Rig& rig = openProject(_editor).spine.rig;
         const int bone = boneNamed(rig, arguments.at("bone").get<std::string>());
         const std::string name = arguments.at("inherit").get<std::string>();
         const TransformMode mode = transformModeNamed(name);
         if (transformModeName(mode) != name)
         {
            throw ToolError("unknown inherit mode " + name);
         }
         _editor.setBoneTransformMode(bone, mode);
         return textResult(rig.bones[bone].name + " inherits " + name);
      }
   );
   add(
      {"copy_transform",
       "Makes a bone copy another bone's rotation, position, scale and shear, e.g. a sword that follows a hand, as Spine's "
       "transform constraint. Nothing moves in the setup pose; from there the bone follows the other one's changes. Key how much "
       "it copies with set_keys (copy, copy_mix).",
       objectSchema(
          {{"bone", stringProperty("The bone that copies")},
           {"from", stringProperty("The bone it copies; not one below it")},
           {"in_parent", booleanProperty("Optional: copy the values relative to the parents instead of the placement on the stage")},
           {"add", booleanProperty("Optional: add the other bone's transform to the bone's own instead of replacing it")},
           {"mix",
            {{"type", "object"},
             {"description", "Optional: how much it copies without animation, 0 to 1 each: rotate, x, y, scale_x, scale_y, shear"}}}},
          {"bone", "from"}
       )},
      [this](const Json& arguments)
      {
         const Rig& rig = projectInRigMode(_editor).spine.rig;
         const int bone = boneNamed(rig, arguments.at("bone").get<std::string>());
         const int target = boneNamed(rig, arguments.at("from").get<std::string>());
         _editor.selectBone(bone);
         if (!_editor.canSelectedBoneCopy(target))
         {
            throw ToolError("choose another bone that is not below " + rig.bones[bone].name + ", for a bone that copies nothing yet");
         }
         _editor.copyTransformToSelectedBone(target);
         const int constraint = rig.transformConstraintContaining(bone);
         TransformConstraintData data = rig.transformConstraints[constraint];
         data.isLocal = arguments.value("in_parent", false);
         data.isRelative = arguments.value("add", false);
         data.setup = transformMixFrom(data.setup, arguments.value("mix", Json::object()));
         keepInPlace(data, rig);
         if (data != rig.transformConstraints[constraint])
         {
            _editor.setTransformConstraint(constraint, data);
         }
         return textResult(rig.bones[bone].name + " copies " + rig.bones[target].name + " (constraint " + data.name + ")");
      }
   );
   add(
      {"stop_copying_transform",
       "Makes a bone that copies another (copy_transform) move on its own again.",
       objectSchema({{"bone", stringProperty("The bone that copies")}}, {"bone"})},
      [this](const Json& arguments)
      {
         const Rig& rig = projectInRigMode(_editor).spine.rig;
         const int bone = boneNamed(rig, arguments.at("bone").get<std::string>());
         const int constraint = rig.transformConstraintContaining(bone);
         if (constraint < 0)
         {
            throw ToolError(rig.bones[bone].name + " copies no other bone");
         }
         _editor.stopCopyingTransform(constraint);
         return textResult(rig.bones[bone].name + " moves on its own");
      }
   );
   add(
      {"rename",
       "Renames a part (its bone too) or a bone.",
       objectSchema(
          {{"part", stringProperty("The part to rename")},
           {"bone", stringProperty("Or the bone to rename")},
           {"name", stringProperty("The new name")}},
          {"name"}
       )},
      [this](const Json& arguments)
      {
         Rig& rig = openProject(_editor).spine.rig;
         const std::string name = arguments.at("name").get<std::string>();
         if ((rig.findBone(name) >= 0) || (rig.findSlot(name) >= 0))
         {
            throw ToolError("the name " + name + " is taken");
         }
         if (arguments.contains("part"))
         {
            const int part = partNamed(rig, arguments["part"].get<std::string>());
            _editor.editRig("rename " + rig.slots[part].name, [&] { renamePart(rig, part, name); });
         }
         else
         {
            const int bone = boneNamed(rig, arguments.at("bone").get<std::string>());
            _editor.editRig("rename " + rig.bones[bone].name, [&] { renameBone(rig, bone, name); });
         }
         return textResult("Renamed to " + name + ".");
      }
   );
}
