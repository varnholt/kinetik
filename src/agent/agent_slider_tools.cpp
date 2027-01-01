#include <algorithm>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/slider_edits.h"
#include "editor/editor.h"

// Sliders: making, driving and moving them as the Properties panel does.

namespace
{
int sliderNamed(const Rig& rig, const std::string& name)
{
   const int slider = rig.findSlider(name);
   if (slider < 0)
   {
      throw ToolError("there is no slider " + name);
   }
   return slider;
}

Json describeSlider(Editor& editor, int slider)
{
   const SliderConstraintData& data = editor.rig().sliders[slider];
   const SliderValue& value = editor.pose().sliders[slider];
   Json out{
      {"slider", data.name},
      {"animation", data.animation},
      {"last_frame", data.played.lastKeyFrame()},
      {"amount", value.mix},
      {"add", data.isAdditive},
      {"loop", data.isLooped}
   };
   if (data.isDrivenByBone())
   {
      const double first = data.from - ((data.framesPerUnit == 0) ? 0 : (data.to / data.framesPerUnit));
      out["bone"] = editor.rig().bones[data.source].name;
      out["property"] = bonePropertyName(data.property);
      out["from"] = first;
      out["to"] = (data.framesPerUnit == 0) ? first : (first + (data.played.lastKeyFrame() / data.framesPerUnit));
   }
   else
   {
      out["frame"] = value.frame;
   }
   return out;
}

Json changeSlider(Editor& editor, int slider, const Json& arguments)
{
   SliderConstraintData data = editor.rig().sliders[slider];
   const bool isPropertyGiven = arguments.contains("property");
   const auto property = isPropertyGiven ? bonePropertyNamed(arguments["property"].get<std::string>()) : data.property;
   if (!property)
   {
      throw ToolError("property is one of rotate, x, y, scaleX, scaleY, shearY");
   }
   if (arguments.contains("bone") || isPropertyGiven)
   {
      const std::string bone = arguments.value("bone", "");
      const int source = bone.empty() ? (arguments.contains("bone") ? -1 : data.source) : boneNamed(editor.rig(), bone);
      driveSlider(data, editor.rig(), source, *property);
   }
   if (arguments.contains("from") || arguments.contains("to"))
   {
      if (!data.isDrivenByBone() || !arguments.contains("from") || !arguments.contains("to") || (arguments["from"] == arguments["to"]))
      {
         throw ToolError("from and to go together, differ, and need a bone that drives the slider");
      }
      data.from = arguments["from"].get<double>();
      data.to = 0;
      data.framesPerUnit = std::max(1, data.played.lastKeyFrame()) / (arguments["to"].get<double>() - data.from);
   }
   data.isAdditive = arguments.value("add", data.isAdditive);
   data.isLooped = arguments.value("loop", data.isLooped);
   if (arguments.contains("frame") && data.isDrivenByBone())
   {
      throw ToolError("the bone " + editor.rig().bones[data.source].name + " sets the frame of this slider");
   }
   if (data != editor.rig().sliders[slider])
   {
      editor.setSlider(slider, data);
   }
   if (arguments.contains("frame") || arguments.contains("amount"))
   {
      SliderValue value = editor.pose().sliders[slider];
      value.frame = arguments.value("frame", value.frame);
      value.mix = std::clamp(arguments.value("amount", value.mix), 0.0, 1.0);
      editor.setSliderValue(slider, value);
   }
   return textResult(describeSlider(editor, slider).dump());
}

Json sliderArguments(Json properties)
{
   properties["bone"] = stringProperty("Optional: the bone that drives it; empty for none");
   properties["property"] = stringProperty("With bone: rotate (default), x, y, scaleX, scaleY or shearY, relative to its parent");
   properties["from"] = numberProperty("With bone and to: the property's value on the first frame, in degrees, pixels or as a factor");
   properties["to"] = numberProperty("With bone and from: its value on the last frame");
   properties["add"] = {{"type", "boolean"}, {"description", "Add its movement to the pose instead of replacing it"}};
   properties["loop"] = {{"type", "boolean"}, {"description", "Start over past the last frame"}};
   properties["frame"] = numberProperty("The frame of its animation it shows, if no bone drives it");
   properties["amount"] = numberProperty("How much of it shows, 0 to 1");
   return properties;
}
}  // namespace

void AgentTools::addSliderTools()
{
   add(
      {"add_slider",
       "Adds a slider: a dial that plays an animation on top of whatever else plays, set by hand, by keys or by a bone. Needs Spine "
       "4.3 in games. frame and amount are keyed on the current frame while an animation is open, else they are the setup.",
       objectSchema(sliderArguments({{"animation", stringProperty("The animation it plays")}}), {"animation"})},
      [this](const Json& arguments)
      {
         const Project& project = openProject(_editor);
         const std::string animation = arguments.at("animation").get<std::string>();
         if (std::ranges::find(project.spine.animations, animation, &Animation::name) == project.spine.animations.end())
         {
            throw ToolError("there is no animation " + animation);
         }
         return changeSlider(_editor, _editor.addSliderFor(animation), arguments);
      }
   );
   add(
      {"set_slider",
       "Changes a slider; returns it as it is then. frame and amount are keyed on the current frame while an animation is open.",
       objectSchema(sliderArguments({{"slider", stringProperty("The slider")}}), {"slider"})},
      [this](const Json& arguments)
      { return changeSlider(_editor, sliderNamed(openProject(_editor).spine.rig, arguments.at("slider").get<std::string>()), arguments); }
   );
   add(
      {"delete_slider", "Deletes a slider; its animation stays.", objectSchema({{"slider", stringProperty("The slider")}}, {"slider"})},
      [this](const Json& arguments)
      {
         const std::string name = arguments.at("slider").get<std::string>();
         _editor.deleteSlider(sliderNamed(openProject(_editor).spine.rig, name));
         return textResult("Deleted " + name);
      }
   );
}
