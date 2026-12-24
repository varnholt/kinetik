#include "plugins/plugin_edits.h"

#include <algorithm>
#include <stdexcept>

#include "core/image.h"
#include "core/project.h"
#include "core/skins.h"
#include "io/project_settings.h"

namespace
{
using Json = nlohmann::ordered_json;

void fail(const std::string& what)
{
   throw std::invalid_argument(what);
}

Animation& animationNamed(Project& project, const std::string& name)
{
   const auto it = std::ranges::find(project.spine.animations, name, &Animation::name);
   if (it == project.spine.animations.end())
   {
      fail("no animation " + name);
   }
   return *it;
}

int boneNamed(const Rig& rig, const std::string& name)
{
   const int bone = rig.findBone(name);
   if (bone < 0)
   {
      fail("no bone " + name);
   }
   return bone;
}

int partNamed(const Rig& rig, const std::string& name)
{
   const int slot = rig.findSlot(name);
   if (slot < 0)
   {
      fail("no part " + name);
   }
   return slot;
}

int skinNamed(const Rig& rig, const std::string& name)
{
   const std::optional<int> skin = rig.findSkin(name);
   if (!skin || (*skin == defaultSkin))
   {
      fail("no skin " + name + " (the default skin is the parts themselves)");
   }
   return *skin;
}

Json vec2Keys(const Keys<Vec2>& keys)
{
   Json list = Json::array();
   for (const Key<Vec2>& key : keys)
   {
      list.push_back({{"frame", key.frame}, {"x", key.value.x}, {"y", key.value.y}});
   }
   return list;
}

Json colorJson(const Color& color)
{
   return {{"r", color.r}, {"g", color.g}, {"b", color.b}, {"a", color.a}};
}

Json eventValueJson(const EventValue& value)
{
   return {{"int", value.intValue}, {"float", value.floatValue}, {"string", value.stringValue}};
}

Json boneKeys(const Rig& rig, const Animation& animation)
{
   Json bones = Json::object();
   for (const auto& [bone, timelines] : animation.bones)
   {
      if ((bone < 0) || (bone >= static_cast<int>(rig.bones.size())))
      {
         continue;
      }
      Json rotate = Json::array();
      for (const Key<double>& key : timelines.rotate)
      {
         rotate.push_back({{"frame", key.frame}, {"value", key.value}});
      }
      bones[rig.bones[static_cast<size_t>(bone)].name] = {
         {"rotate", rotate}, {"move", vec2Keys(timelines.translate)}, {"scale", vec2Keys(timelines.scale)}
      };
   }
   return bones;
}

// By part name: the image keys (no image: hidden) and the colour keys.
Json partKeys(const Rig& rig, const Animation& animation)
{
   Json parts = Json::object();
   const auto isPart = [&rig](int slot) { return (slot >= 0) && (slot < static_cast<int>(rig.slots.size())); };
   for (const auto& [slot, keys] : animation.attachments)
   {
      if (!isPart(slot))
      {
         continue;
      }
      Json images = Json::array();
      for (const Key<AttachmentName>& key : keys)
      {
         Json entry = {{"frame", key.frame}};
         if (key.value)
         {
            entry["image"] = *key.value;
         }
         images.push_back(entry);
      }
      parts[rig.slots[static_cast<size_t>(slot)].name]["image"] = images;
   }
   for (const auto& [slot, keys] : animation.colors)
   {
      if (!isPart(slot))
      {
         continue;
      }
      Json colors = Json::array();
      for (const Key<Color>& key : keys)
      {
         Json entry = colorJson(key.value);
         entry["frame"] = key.frame;
         colors.push_back(entry);
      }
      parts[rig.slots[static_cast<size_t>(slot)].name]["color"] = colors;
   }
   return parts;
}

Json eventKeys(const Rig& rig, const Animation& animation)
{
   Json events = Json::object();
   for (const auto& [event, keys] : animation.events)
   {
      if ((event < 0) || (event >= static_cast<int>(rig.events.size())))
      {
         continue;
      }
      Json list = Json::array();
      for (const Key<EventValue>& key : keys)
      {
         Json entry = eventValueJson(key.value);
         entry["frame"] = key.frame;
         list.push_back(entry);
      }
      events[rig.events[static_cast<size_t>(event)].name] = list;
   }
   return events;
}

Json animationJson(const Rig& rig, const Animation& animation)
{
   return {
      {"name", animation.name},
      {"frames", animation.frameCount},
      {"fps", framesPerSecond(animation.frameMilliseconds)},
      {"loop", loopModeName(animation.loopMode)},
      {"bones", boneKeys(rig, animation)},
      {"parts", partKeys(rig, animation)},
      {"events", eventKeys(rig, animation)}
   };
}
}  // namespace

namespace pluginEdits
{
void keyRotate(Project& project, const std::string& animation, const std::string& bone, int frame, double degrees)
{
   Animation& target = animationNamed(project, animation);
   setKey(target.bones[boneNamed(project.spine.rig, bone)].rotate, frame, degrees);
}

void keyMove(Project& project, const std::string& animation, const std::string& bone, int frame, double x, double y)
{
   Animation& target = animationNamed(project, animation);
   setKey(target.bones[boneNamed(project.spine.rig, bone)].translate, frame, Vec2{x, y});
}

void keyScale(Project& project, const std::string& animation, const std::string& bone, int frame, double x, double y)
{
   Animation& target = animationNamed(project, animation);
   setKey(target.bones[boneNamed(project.spine.rig, bone)].scale, frame, Vec2{x, y});
}

void keyImage(Project& project, const std::string& animation, const std::string& part, int frame, const std::optional<std::string>& image)
{
   Animation& target = animationNamed(project, animation);
   const Rig& rig = project.spine.rig;
   const int slot = partNamed(rig, part);
   const std::vector<std::string> images = rig.attachmentNames(slot);
   if (image && (std::ranges::find(images, *image) == images.end()))
   {
      fail("the part " + part + " has no image " + *image);
   }
   // Images swap at once, as when keyed in the editor.
   Keys<AttachmentName>& keys = target.attachments[slot];
   setKey(keys, frame, image);
   for (Key<AttachmentName>& key : keys)
   {
      key.curve.type = CurveType::Stepped;
   }
}

void keyColor(Project& project, const std::string& animation, const std::string& part, int frame, const Color& color)
{
   Animation& target = animationNamed(project, animation);
   const int slot = partNamed(project.spine.rig, part);
   setKeyHoldingBefore(target.colors[slot], frame, color, project.spine.rig.slots[static_cast<size_t>(slot)].color);
}

void keyEvent(Project& project, const std::string& animation, const std::string& event, int frame, const std::optional<EventValue>& value)
{
   Animation& target = animationNamed(project, animation);
   if (event.empty())
   {
      fail("an event needs a name");
   }
   Rig& rig = project.spine.rig;
   if (rig.findEvent(event) < 0)
   {
      rig.events.push_back({event, {}, {}});
   }
   const int index = rig.findEvent(event);
   setKey(target.events[index], frame, value.value_or(rig.events[static_cast<size_t>(index)].defaults));
}

void addAnimation(Project& project, const std::string& name, int frameCount)
{
   if (frameCount < 1)
   {
      fail("an animation needs at least one frame");
   }
   if (std::ranges::find(project.spine.animations, name, &Animation::name) != project.spine.animations.end())
   {
      fail("there is already an animation " + name);
   }
   Animation animation;
   animation.name = name;
   animation.frameCount = frameCount;
   project.spine.animations.push_back(std::move(animation));
}

void addSkin(Project& project, const std::string& name)
{
   if (name.empty() || project.spine.rig.findSkin(name))
   {
      fail("there is already a skin " + name);
   }
   project.spine.rig.skins.push_back({name, {}});
}

void removeSkin(Project& project, const std::string& name)
{
   std::vector<Skin>& skins = project.spine.rig.skins;
   skins.erase(skins.begin() + skinNamed(project.spine.rig, name));
}

void setSkinImage(
   Project& project,
   const std::string& skin,
   const std::string& part,
   const std::optional<std::string>& image,
   const std::string& attachment
)
{
   Rig& rig = project.spine.rig;
   const int skinIndex = skinNamed(rig, skin);
   const int slot = partNamed(rig, part);
   const std::string name = !attachment.empty() ? attachment : rig.slots[static_cast<size_t>(slot)].setupAttachment.value_or(std::string());
   const RegionAttachment* base = findAttachmentInAnySkin(rig, slot, name);
   if (base == nullptr)
   {
      fail("the part " + part + " has no image " + name);
   }
   if (!image)
   {
      rig.skins[static_cast<size_t>(skinIndex)].remove(slot, name);
      return;
   }
   const auto loaded = loadPng(project.spine.imagesFolder / (*image + ".png"));
   if (!loaded)
   {
      fail("no image " + *image + ".png in " + project.spine.imagesFolder.string());
   }
   const RegionAttachment swapped = swappedPart(*base, project.image(base->imageName()), *image, &*loaded);
   rig.skins[static_cast<size_t>(skinIndex)].set(slot, swapped);
}

void addEvent(Project& project, const std::string& name, const EventValue& defaults)
{
   Rig& rig = project.spine.rig;
   if (name.empty() || (rig.findEvent(name) >= 0))
   {
      fail("there is already an event " + name);
   }
   rig.events.push_back({name, defaults, {}});
}

Json projectView(const Project& project)
{
   const Rig& rig = project.spine.rig;
   Json bones = Json::array();
   for (const BoneData& bone : rig.bones)
   {
      Json entry = {{"name", bone.name}};
      if (bone.parent >= 0)
      {
         entry["parent"] = rig.bones[static_cast<size_t>(bone.parent)].name;
      }
      entry.update(
         {{"x", bone.position.x},
          {"y", bone.position.y},
          {"rotation", bone.rotation},
          {"scale_x", bone.scale.x},
          {"scale_y", bone.scale.y},
          {"length", bone.length}}
      );
      bones.push_back(entry);
   }
   Json parts = Json::array();
   for (size_t slot = 0; slot < rig.slots.size(); ++slot)
   {
      const SlotData& data = rig.slots[slot];
      Json entry = {{"name", data.name}, {"bone", rig.bones[static_cast<size_t>(data.bone)].name}};
      if (data.setupAttachment)
      {
         entry["image"] = *data.setupAttachment;
      }
      entry["images"] = rig.attachmentNames(static_cast<int>(slot));
      entry["color"] = colorJson(data.color);
      parts.push_back(entry);
   }
   Json skins = Json::array();
   for (const Skin& skin : rig.skins)
   {
      skins.push_back(skin.name);
   }
   Json events = Json::array();
   for (const EventData& event : rig.events)
   {
      Json entry = eventValueJson(event.defaults);
      entry["name"] = event.name;
      events.push_back(entry);
   }
   Json animations = Json::array();
   for (const Animation& animation : project.spine.animations)
   {
      animations.push_back(animationJson(rig, animation));
   }
   return {
      {"file", project.projectFile().string()},
      {"bones", bones},
      {"parts", parts},
      {"skins", skins},
      {"events", events},
      {"animations", animations}
   };
}
}  // namespace pluginEdits
