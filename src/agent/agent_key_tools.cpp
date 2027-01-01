#include <algorithm>
#include <cctype>
#include <optional>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/key_edits.h"
#include "core/path_attachments.h"
#include "editor/editor.h"

// Keys: setting them the way posing in the editor does (auto key on), pushing path points,
// deleting and listing them.

namespace
{
constexpr int pointVertex = 1;  // a path point's own vertex sits between its two handles

struct ChannelInfo
{
   Channel channel;
   const char* name;
};

constexpr ChannelInfo channelNames[]{
   {Channel::Rotate, "rotate"},
   {Channel::Translate, "move"},
   {Channel::Scale, "scale"},
   {Channel::Shear, "shear"},
   {Channel::Attachment, "picture"},
   {Channel::Ik, "ik"},
   {Channel::TransformMix, "copy"},
   {Channel::SliderFrame, "slider_frame"},
   {Channel::SliderMix, "slider_amount"},
   {Channel::PathPosition, "path_position"},
   {Channel::PathSpacing, "path_spacing"},
   {Channel::PathMix, "path_mix"},
   {Channel::Color, "color"},
   {Channel::DarkColor, "tint_black"},
   {Channel::DrawOrder, "draw_order"},
   {Channel::Event, "event"},
   {Channel::Deform, "mesh"},
   {Channel::Sequence, "images"},
   {Channel::PhysicsInertia, "sway_inertia"},
   {Channel::PhysicsStrength, "sway_strength"},
   {Channel::PhysicsDamping, "sway_damping"},
   {Channel::PhysicsMass, "sway_mass"},
   {Channel::PhysicsWind, "sway_wind"},
   {Channel::PhysicsGravity, "sway_gravity"},
   {Channel::PhysicsMix, "sway_mix"},
   {Channel::PhysicsReset, "sway_reset"},
};

const char* channelName(Channel channel)
{
   return std::ranges::find(channelNames, channel, &ChannelInfo::channel)->name;
}

Channel channelNamed(const std::string& name)
{
   const auto found = std::ranges::find_if(channelNames, [&name](const ChannelInfo& info) { return name == info.name; });
   if (found == std::end(channelNames))
   {
      throw ToolError(
         "no channel " + name +
         "; channels are rotate, move, scale, shear, picture, ik, copy, path_position, path_spacing, path_mix, color, tint_black, "
         "draw_order, "
         "event, mesh, images, sway_inertia, sway_strength, sway_damping, sway_mass, sway_wind, sway_gravity, sway_mix, sway_reset"
      );
   }
   return found->channel;
}

bool isPartChannel(Channel channel)
{
   return (channel == Channel::Attachment) || (channel == Channel::Color) || (channel == Channel::DarkColor) ||
          (channel == Channel::Deform) || (channel == Channel::Sequence);
}

bool isPathChannel(Channel channel)
{
   return (channel == Channel::PathPosition) || (channel == Channel::PathSpacing) || (channel == Channel::PathMix);
}

// The physics setting a channel keys, or nullopt (also for resets).
std::optional<size_t> physicsPropertyOf(Channel channel)
{
   for (size_t p = 0; p < physicsProperties.size(); ++p)
   {
      if (physicsChannel(p) == channel)
      {
         return p;
      }
   }
   return std::nullopt;
}

bool isPhysicsChannel(Channel channel)
{
   return physicsPropertyOf(channel).has_value() || (channel == Channel::PhysicsReset);
}

// The swaying bone a physics key belongs to, or "all" for the whole skeleton's keys.
std::string swayName(const Rig& rig, int constraint)
{
   return (constraint == allPhysicsConstraints) ? std::string("all") : rig.bones[rig.physicsConstraints[constraint].bone].name;
}

std::string targetName(const Rig& rig, const KeyRef& key)
{
   if (isBoneChannel(key.channel))
   {
      return rig.bones[key.target].name;
   }
   if (isPartChannel(key.channel))
   {
      return rig.slots[key.target].name;
   }
   if (isPathChannel(key.channel))
   {
      return rig.pathConstraints[key.target].name;
   }
   if (isPhysicsChannel(key.channel))
   {
      return swayName(rig, key.target);
   }
   switch (key.channel)
   {
      case Channel::Ik:
         return rig.ikConstraints[key.target].name;
      case Channel::SliderFrame:
      case Channel::SliderMix:
         return rig.sliders[key.target].name;
      case Channel::TransformMix:
         return rig.transformConstraints[key.target].name;
      case Channel::Event:
         return rig.events[key.target].name;
      default:
         return {};
   }
}

// "Ease in-out", "ease in-out" and "stepped" (for "Stepped (hold)") all name an easing preset.
std::string easingKey(std::string label)
{
   label = label.substr(0, label.find(" ("));
   std::ranges::transform(label, label.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return label;
}

std::string easingLabels()
{
   std::string labels;
   for (const EasingPreset& preset : easingPresets())
   {
      labels += std::string(labels.empty() ? "" : ", ") + easingKey(preset.label);
   }
   return labels;
}

Curve easingNamed(const std::string& name)
{
   for (const EasingPreset& preset : easingPresets())
   {
      if (easingKey(preset.label) == easingKey(name))
      {
         return preset.curve;
      }
   }
   throw ToolError("no easing " + name + "; easings are " + easingLabels());
}

Color colorFrom(const Json& value)
{
   if (!value.is_array() || (value.size() < 3) || (value.size() > 4))
   {
      throw ToolError("a colour is given as [r, g, b] or [r, g, b, a], each 0 to 1");
   }
   return {value[0].get<double>(), value[1].get<double>(), value[2].get<double>(), (value.size() == 4) ? value[3].get<double>() : 1.0};
}

// One entry of set_keys, with its names already looked up.
struct KeyItem
{
   int frame = 0;
   int bone = -1;
   std::optional<double> rotate;
   std::optional<Vec2> move;
   std::optional<Vec2> scale;
   std::optional<Vec2> shear;
   int part = -1;
   std::optional<Color> color;
   std::optional<Color> tintBlack;
   std::optional<AttachmentName> picture;
   Json images;  // a sequence picture's image: index, plays, frames_each
   int ik = -1;
   Json ikValues;
   int copy = -1;  // a transform constraint
   Json copyMix;
   std::optional<DrawOrder> drawOrder;
   std::string event;
   Json eventValues;
   std::optional<Curve> easing;
};

DrawOrder drawOrderFrom(const Rig& rig, const Json& names)
{
   DrawOrder order;
   for (const Json& name : names)
   {
      order.push_back(partNamed(rig, name.get<std::string>()));
   }
   return completeDrawOrder(order, static_cast<int>(rig.slots.size()));
}

KeyItem readKeyItem(const Rig& rig, const Animation& animation, const Json& entry)
{
   KeyItem item;
   item.frame = entry.at("frame").get<int>();
   if ((item.frame < 0) || (item.frame > animation.frameCount))
   {
      throw ToolError(
         "frame " + std::to_string(item.frame) + " is outside " + animation.name + " (0 to " + std::to_string(animation.frameCount) + ")"
      );
   }
   if (entry.contains("bone"))
   {
      item.bone = boneNamed(rig, entry["bone"].get<std::string>());
      item.rotate = entry.contains("rotate") ? std::optional(entry["rotate"].get<double>()) : std::nullopt;
      item.move = entry.contains("move") ? std::optional(pointFrom(entry["move"])) : std::nullopt;
      item.scale = entry.contains("scale") ? std::optional(pointFrom(entry["scale"])) : std::nullopt;
      item.shear = entry.contains("shear") ? std::optional(pointFrom(entry["shear"])) : std::nullopt;
   }
   if (entry.contains("part"))
   {
      item.part = partNamed(rig, entry["part"].get<std::string>());
      item.color = entry.contains("color") ? std::optional(colorFrom(entry["color"])) : std::nullopt;
      item.tintBlack = entry.contains("tint_black") ? std::optional(colorFrom(entry["tint_black"])) : std::nullopt;
      item.images = entry.value("images", Json());
      if (entry.contains("picture"))
      {
         const Json& picture = entry["picture"];
         const std::vector<std::string> pictures = rig.attachmentNames(item.part);
         if (!picture.is_null() && (std::ranges::find(pictures, picture.get<std::string>()) == pictures.end()))
         {
            throw ToolError(entry["part"].get<std::string>() + " has no picture " + picture.dump());
         }
         item.picture = picture.is_null() ? AttachmentName{} : AttachmentName{picture.get<std::string>()};
      }
   }
   if (entry.contains("ik"))
   {
      item.ik = ikNamed(rig, entry["ik"].get<std::string>());
      item.ikValues = entry;
   }
   if (entry.contains("copy"))
   {
      const std::string name = entry["copy"].get<std::string>();
      item.copy = rig.findTransformConstraint(name);
      if (item.copy < 0)
      {
         throw ToolError("there is no transform constraint " + name);
      }
      item.copyMix = entry.value("copy_mix", Json::object());
   }
   if (entry.contains("draw_order"))
   {
      item.drawOrder = drawOrderFrom(rig, entry["draw_order"]);
   }
   if (entry.contains("event"))
   {
      item.event = entry["event"].get<std::string>();
      item.eventValues = entry;
   }
   if (entry.contains("easing"))
   {
      item.easing = easingNamed(entry["easing"].get<std::string>());
   }
   return item;
}

IkValue changedIk(IkValue value, const Json& entry)
{
   value.mix = entry.value("mix", value.mix);
   value.softness = entry.value("softness", value.softness);
   value.bendPositive = entry.value("bend_positive", value.bendPositive);
   value.stretch = entry.value("stretch", value.stretch);
   value.compress = entry.value("compress", value.compress);
   return value;
}

EventValue eventValue(const Rig& rig, const std::string& name, const Json& entry)
{
   const int known = rig.findEvent(name);
   EventValue value = (known >= 0) ? rig.events[known].defaults : EventValue{};
   value.intValue = entry.value("int", value.intValue);
   value.floatValue = entry.value("float", value.floatValue);
   value.stringValue = entry.value("string", value.stringValue);
   value.volume = entry.value("volume", value.volume);
   value.balance = entry.value("balance", value.balance);
   return value;
}

// Sets the keys of one entry through the editor, as posing with auto key on does. Returns the
// keys it set, for their easing.
KeySelection applyKeyItem(Editor& editor, const KeyItem& item)
{
   KeySelection keyed;
   editor.setFrame(item.frame);
   const auto keyedOn = [&](Channel channel, int target) { keyed.insert({channel, target, item.frame}); };
   if ((item.bone >= 0) && (item.rotate || item.move || item.scale || item.shear))
   {
      Pose pose = editor.pose();
      BoneLocal& local = pose.bones[item.bone];
      local.rotation = item.rotate.value_or(local.rotation);
      local.position = item.move.value_or(local.position);
      local.scale = item.scale.value_or(local.scale);
      local.shear = item.shear.value_or(local.shear);
      editor.applyPose(pose, {item.bone});
      keyedOn(Channel::Rotate, item.bone);
      keyedOn(Channel::Translate, item.bone);
      keyedOn(Channel::Scale, item.bone);
      keyedOn(Channel::Shear, item.bone);
   }
   if ((item.part >= 0) && item.color)
   {
      editor.applySlotColor(item.part, *item.color);
      keyedOn(Channel::Color, item.part);
   }
   if ((item.part >= 0) && item.tintBlack)
   {
      editor.applySlotDarkColor(item.part, *item.tintBlack);
      keyedOn(Channel::DarkColor, item.part);
   }
   if ((item.part >= 0) && item.picture)
   {
      editor.setAttachment(item.part, *item.picture);
   }
   if ((item.part >= 0) && item.images.is_object())
   {
      if (editor.shownSequence(item.part) == nullptr)
      {
         throw ToolError(editor.rig().slots[item.part].name + " shows no sequence picture on that frame");
      }
      SequenceKey key = editor.currentSequenceKey(item.part);
      key.index = item.images.value("index", key.index + 1) - 1;
      key.mode = sequenceModeNamed(item.images.value("plays", std::string(sequenceModeName(key.mode))));
      key.delay = item.images.value("frames_each", key.delay);
      editor.setSequenceKey(item.part, key);
      keyedOn(Channel::Sequence, item.part);
   }
   if (item.ik >= 0)
   {
      editor.setIkValue(item.ik, changedIk(editor.pose().ik[item.ik], item.ikValues));
      keyedOn(Channel::Ik, item.ik);
   }
   if (item.copy >= 0)
   {
      editor.setTransformMix(item.copy, transformMixFrom(editor.pose().transforms[item.copy], item.copyMix));
      keyedOn(Channel::TransformMix, item.copy);
   }
   if (item.drawOrder)
   {
      editor.setDrawOrder(*item.drawOrder);
   }
   if (!item.event.empty())
   {
      editor.setEvent(item.frame, item.event, eventValue(editor.rig(), item.event, item.eventValues));
   }
   return keyed;
}

// Turns auto key on while it lives, so agent edits become keys whatever the artist chose.
class AutoKeyOn
{
public:
   explicit AutoKeyOn(Editor& editor) : _editor(editor), _wasOn(editor.isAutoKeyOn)
   {
      _editor.isAutoKeyOn = true;
   }

   ~AutoKeyOn()
   {
      _editor.isAutoKeyOn = _wasOn;
   }

   AutoKeyOn(const AutoKeyOn&) = delete;
   AutoKeyOn& operator=(const AutoKeyOn&) = delete;

private:
   Editor& _editor;
   bool _wasOn;
};

// Notes for the agent about keys that will not show as it may expect.
std::string ikNotes(const Rig& rig, const std::vector<KeyItem>& items)
{
   std::string notes;
   for (const KeyItem& item : items)
   {
      const int ik = (item.bone >= 0) ? rig.ikConstraintContaining(item.bone) : -1;
      if ((ik >= 0) && item.rotate)
      {
         notes += "\nNote: IK turns " + rig.bones[item.bone].name + "; move its target " + rig.bones[rig.ikConstraints[ik].target].name +
                  " instead, or key the IK mix of " + rig.ikConstraints[ik].name + " down.";
      }
   }
   return notes;
}

Json describeKeyValue(const Rig& rig, const Animation& animation, const KeyRef& key)
{
   const Pose pose = samplePose(rig, animation, key.frame);
   switch (key.channel)
   {
      case Channel::Rotate:
         return readable(pose.bones[key.target].rotation);
      case Channel::Translate:
         return readablePoint(pose.bones[key.target].position);
      case Channel::Scale:
         return readablePoint(pose.bones[key.target].scale);
      case Channel::Shear:
         return readablePoint(pose.bones[key.target].shear);
      case Channel::Attachment:
         return pose.attachments[key.target] ? Json(*pose.attachments[key.target]) : Json();
      case Channel::Color:
      {
         const Color& color = pose.colors[key.target];
         return {readable(color.r), readable(color.g), readable(color.b), readable(color.a)};
      }
      case Channel::DarkColor:
      {
         const Color color = pose.darkColors[key.target].value_or(Color{0, 0, 0});
         return {readable(color.r), readable(color.g), readable(color.b)};
      }
      case Channel::Ik:
      {
         const IkValue& ik = pose.ik[key.target];
         return {
            {"mix", ik.mix},
            {"softness", ik.softness},
            {"bend_positive", ik.bendPositive},
            {"stretch", ik.stretch},
            {"compress", ik.compress}
         };
      }
      case Channel::SliderFrame:
         return pose.sliders[key.target].frame;
      case Channel::SliderMix:
         return pose.sliders[key.target].mix;
      case Channel::TransformMix:
      {
         const TransformMix& mix = pose.transforms[key.target];
         return {
            {"rotate", mix.rotate}, {"x", mix.x}, {"y", mix.y}, {"scale_x", mix.scaleX}, {"scale_y", mix.scaleY}, {"shear", mix.shearY}
         };
      }
      case Channel::DrawOrder:
      {
         Json names = Json::array();
         for (int slot : pose.drawOrder)
         {
            names.push_back(rig.slots[slot].name);
         }
         return names;
      }
      case Channel::Event:
      {
         const Keys<EventValue>& keys = animation.events.at(key.target);
         const EventValue& value = std::ranges::find(keys, key.frame, &Key<EventValue>::frame)->value;
         return {
            {"int", value.intValue},
            {"float", value.floatValue},
            {"string", value.stringValue},
            {"volume", value.volume},
            {"balance", value.balance}
         };
      }
      default:
         break;
   }
   if (const auto property = physicsPropertyOf(key.channel))
   {
      const Keys<double>& keys = animation.physics.at(key.target).*(physicsProperties[*property].keys);
      return readable(std::ranges::find(keys, key.frame, &Key<double>::frame)->value);
   }
   return {};
}

// Whether a key belongs to the bone, part, IK constraint or event the arguments name.
bool matchesTarget(const Rig& rig, const KeyRef& key, const Json& arguments)
{
   if (arguments.contains("bone"))
   {
      return isBoneChannel(key.channel) && (key.target == boneNamed(rig, arguments["bone"].get<std::string>()));
   }
   if (arguments.contains("part"))
   {
      return isPartChannel(key.channel) && (key.target == partNamed(rig, arguments["part"].get<std::string>()));
   }
   if (arguments.contains("ik"))
   {
      return (key.channel == Channel::Ik) && (key.target == ikNamed(rig, arguments["ik"].get<std::string>()));
   }
   if (arguments.contains("event"))
   {
      return (key.channel == Channel::Event) && (rig.events[key.target].name == arguments["event"].get<std::string>());
   }
   if (arguments.contains("sway"))
   {
      return isPhysicsChannel(key.channel) && (swayName(rig, key.target) == arguments["sway"].get<std::string>());
   }
   return true;
}

// The keys of the animation the arguments pick by frame, target and channel.
KeySelection pickedKeys(const Rig& rig, const Animation& animation, const Json& arguments)
{
   const std::optional<Channel> channel =
      arguments.contains("channel") ? std::optional(channelNamed(arguments["channel"].get<std::string>())) : std::nullopt;
   KeySelection picked;
   for (const KeyRef& key : allKeys(animation))
   {
      const bool isOnFrame = !arguments.contains("frame") || (key.frame == arguments["frame"].get<int>());
      const bool isOfChannel = !channel || (key.channel == *channel);
      if (isOnFrame && isOfChannel && matchesTarget(rig, key, arguments))
      {
         picked.insert(key);
      }
   }
   return picked;
}

Json keyFilterProperties()
{
   return {
      {"animation", stringProperty("The animation")},
      {"frame", integerProperty("Optional: only keys on this frame")},
      {"bone", stringProperty("Optional: only this bone's keys")},
      {"part", stringProperty("Optional: only this part's keys (colour, picture, mesh or path points)")},
      {"ik", stringProperty("Optional: only this IK constraint's keys")},
      {"event", stringProperty("Optional: only this event's keys")},
      {"sway", stringProperty("Optional: only the sway (physics) keys of this swaying bone, or \"all\" for the whole skeleton's")},
      {"channel",
       stringProperty(
          "Optional: only rotate, move, scale, shear, picture, ik, copy, color, tint_black, draw_order, event, mesh (pushed points of "
          "a bending part or a path), images or sway_* (inertia, strength, damping, mass, wind, gravity, mix, reset) keys"
       )}
   };
}

Json keyEntrySchema()
{
   return objectSchema(
      {{"frame", integerProperty("The frame, 0 to the frame count; a key on the frame count closes a loop")},
       {"bone", stringProperty("A bone to key")},
       {"rotate",
        numberProperty("The bone's rotation in degrees, counter-clockwise, relative to its parent (like the setup pose's rotation)")},
       {"move", pointProperty("The bone's position [x, y] relative to its parent (like the setup pose's position)")},
       {"scale", pointProperty("The bone's scale [x, y]")},
       {"shear", pointProperty("The bone's shear [x, y] in degrees: x leans its length, y its width")},
       {"part", stringProperty("A part to key")},
       {"color", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "The part's tint [r, g, b] or [r, g, b, a], 0 to 1"}}
       },
       {"tint_black",
        {{"type", "array"},
         {"items", {{"type", "number"}}},
         {"description", "The part's tint black [r, g, b], 0 to 1: the colour its black pixels take (turns tint black on)"}}},
       {"picture", {{"type", {"string", "null"}}, {"description", "The picture the part shows, or null to hide it"}}},
       {"images",
        {{"type", "object"},
         {"description",
          "A sequence picture the part shows (one that plays numbered images): index (from 1), plays (hold, once, loop, "
          "pingpong, onceReverse, loopReverse, pingpongReverse) and frames_each (animation frames per image)"}}},
       {"ik", stringProperty("An IK constraint (hand or foot) to key")},
       {"mix", numberProperty("IK: how strongly it pulls, 0 to 1")},
       {"softness", numberProperty("IK: how far before full reach the limb eases out")},
       {"bend_positive", booleanProperty("IK: which way the elbow or knee bends")},
       {"stretch", booleanProperty("IK: the limb grows to reach")},
       {"compress", booleanProperty("IK: the bone shrinks when the target is closer")},
       {"copy", stringProperty("A transform constraint (a bone copying another, see copy_transform) to key")},
       {"copy_mix",
        {{"type", "object"},
         {"description", "Copy: how much of the other bone it takes, 0 to 1 each: rotate, x, y, scale_x, scale_y, shear"}}},
       {"draw_order", stringListProperty("Every part from back to front; parts left out go to the front")},
       {"event", stringProperty("An event to fire on the frame; a new name adds the event")},
       {"int", integerProperty("Event: its whole number")},
       {"float", numberProperty("Event: its decimal number")},
       {"string", stringProperty("Event: its text")},
       {"volume", numberProperty("Event: how loud its sound is, 1 as recorded (see set_event_sound)")},
       {"balance", numberProperty("Event: from which side its sound comes, -1 left to 1 right")},
       {"easing", stringProperty("Optional: how the keys ease towards the next ones: " + easingLabels())}},
      {"frame"}
   );
}
}  // namespace

void AgentTools::addKeyTools()
{
   add(
      {"set_keys",
       "Sets keys in an animation the way posing in the editor does with auto key on, all as one undo step. Each entry names a "
       "frame and what to key there: a bone (rotate, move, scale), a part (color, picture), an IK constraint (mix, bend, ...), "
       "the draw order or an event. Values are absolute, like the setup pose's in describe_project. To move a hand or foot, key "
       "the move of its IK target bone. The editor shows the animation at the last frame keyed.",
       objectSchema(
          {{"animation", stringProperty("The animation")},
           {"keys", {{"type", "array"}, {"items", keyEntrySchema()}, {"description", "The keys to set"}}}},
          {"animation", "keys"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const int index = animationNamed(project, arguments.at("animation").get<std::string>());
         const Rig& rig = project.spine.rig;
         std::vector<KeyItem> items;
         for (const Json& entry : arguments.at("keys"))
         {
            items.push_back(readKeyItem(rig, project.spine.animations[index], entry));
         }
         if (items.empty())
         {
            throw ToolError("no keys given");
         }
         const AutoKeyOn autoKey(_editor);
         _editor.selectAnimation(index);
         _editor.editAsOne(
            "set keys",
            [&]
            {
               for (const KeyItem& item : items)
               {
                  const KeySelection keyed = applyKeyItem(_editor, item);
                  if (item.easing)
                  {
                     _editor.edit("", [&] { setEasing(*_editor.animation(), existingKeys(*_editor.animation(), keyed), *item.easing); });
                  }
               }
            }
         );
         const std::string entries = std::to_string(items.size()) + ((items.size() == 1) ? " entry" : " entries");
         return textResult("Keyed " + entries + " in " + project.spine.animations[index].name + "." + ikNotes(rig, items));
      }
   );
   add(
      {"push_path_point",
       std::string("Pushes a point or handle of a path on one frame of an animation and keys it, like dragging it with the "
                   "push tool (Spine's path deform keys); the path's chain follows. One undo step. "
       ) + rigSpaceNote,
       objectSchema(
          {{"animation", stringProperty("The animation")},
           {"frame", integerProperty("The frame")},
           {"path", stringProperty("The part (slot) that shows the path")},
           {"point", integerProperty("The path's point, counted from 0")},
           {"handle", stringProperty("Optional: before or after, to push that handle of the point instead of the point")},
           {"to", pointProperty("Where the point or handle goes, in rig space")}},
          {"animation", "frame", "path", "point", "to"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const int index = animationNamed(project, arguments.at("animation").get<std::string>());
         const Rig& rig = project.spine.rig;
         const int slot = partNamed(rig, arguments.at("path").get<std::string>());
         const int frame = arguments.at("frame").get<int>();
         const int skin = _editor.shownSkin();
         Animation& animation = project.spine.animations[index];
         const Pose pose = samplePose(rig, animation, frame);
         const PathAttachment* path = shownPath(rig, pose, slot, skin);
         if (path == nullptr)
         {
            throw ToolError(rig.slots[slot].name + " shows no path on frame " + std::to_string(frame));
         }
         const int point = arguments.at("point").get<int>();
         if ((point < 0) || (point >= path->pointCount()))
         {
            throw ToolError("the path has points 0 to " + std::to_string(path->pointCount() - 1));
         }
         const std::string handle = arguments.value("handle", "");
         if (!handle.empty() && (handle != "before") && (handle != "after"))
         {
            throw ToolError("handle is before or after");
         }
         const int side = handle.empty() ? 0 : ((handle == "before") ? -1 : 1);
         const int vertex = (point * verticesPerPathPoint) + pointVertex + side;
         const WorldPose world = solveWorld(rig, pose, skin);
         const std::vector<Vec2> vertices = shownPathVertices(rig, pose, world, slot, skin, *path);
         VertexOffsets offsets = posePathDeformOf(rig, pose, slot, skin, *path);
         pushPathVertexTo(*path, world.bones, rig.slots[slot].bone, vertex, vertices[vertex], pointFrom(arguments.at("to")), offsets);
         const DeformTarget target = pathDeformTargetOf(rig, slot, path->name, skin);
         _editor.selectAnimation(index);
         _editor.edit("push path point", [&] { setKeyHoldingBefore(animation.deforms[target], frame, offsets, VertexOffsets{}); });
         _editor.setFrame(frame);
         return textResult(
            "Pushed point " + std::to_string(point) + " of " + rig.slots[slot].name + " on frame " + std::to_string(frame) + "."
         );
      }
   );
   add(
      {"delete_keys",
       "Deletes the keys of an animation that match all filters given (one undo step). Give at least a frame or what the keys "
       "belong to.",
       objectSchema(keyFilterProperties(), {"animation"})},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const int index = animationNamed(project, arguments.at("animation").get<std::string>());
         const bool hasFilter = std::ranges::any_of(
            keyFilterProperties().items(),
            [&](const auto& property) { return (property.key() != "animation") && arguments.contains(property.key()); }
         );
         if (!hasFilter)
         {
            throw ToolError("give a frame, bone, part, ik, event, sway or channel, so not every key goes");
         }
         Animation& animation = project.spine.animations[index];
         const KeySelection picked = pickedKeys(project.spine.rig, animation, arguments);
         _editor.edit("delete keys", [&] { deleteKeys(animation, picked); });
         return textResult("Deleted " + std::to_string(picked.size()) + " keys.");
      }
   );
   add(
      {"list_keys",
       "The keys of an animation: frame, channel, what they belong to and the value there (bones: rotation, position and scale "
       "relative to the parent, as set_keys takes them).",
       objectSchema(keyFilterProperties(), {"animation"})},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const Rig& rig = project.spine.rig;
         const Animation& animation = project.spine.animations[animationNamed(project, arguments.at("animation").get<std::string>())];
         Json keys = Json::array();
         for (const KeyRef& key : pickedKeys(rig, animation, arguments))
         {
            keys.push_back(
               {{"frame", key.frame},
                {"channel", channelName(key.channel)},
                {"of", targetName(rig, key)},
                {"value", describeKeyValue(rig, animation, key)}}
            );
         }
         return textResult(keys.dump());
      }
   );
}
