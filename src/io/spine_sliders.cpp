#include "io/spine_sliders.h"

#include <cmath>

#include <nlohmann/json.hpp>

#include "io/json_fields.h"
#include "io/json_member.h"

namespace
{
using Json = nlohmann::ordered_json;

constexpr const char* listName = "slider";

// Without the noise of counting in frames meanwhile, so an unchanged slider keeps its numbers.
double seconds(double frames, double frameMs)
{
   constexpr double precision = 1e6;
   return std::round(frames * frameMs / millisecondsPerSecond * precision) / precision;
}
}  // namespace

void readSliders(const Json& root, Rig& rig, const std::function<double(const std::string& animation)>& frameMsOf)
{
   const auto list = root.find(listName);
   if ((list == root.end()) || !list->is_array())
   {
      return;
   }
   for (const Json& entry : *list)
   {
      SliderConstraintData slider;
      slider.name = entry.value("name", "");
      slider.order = entry.value("order", 0);
      slider.animation = entry.value("animation", "");
      slider.played.frameMilliseconds = frameMsOf(slider.animation);
      const double framesPerSecond = millisecondsPerSecond / slider.played.frameMilliseconds;
      slider.isAdditive = entry.value("additive", false);
      slider.isLooped = entry.value("loop", false);
      slider.setup = {numberOr(entry, "time", 0) * framesPerSecond, numberOr(entry, "mix", 1)};
      if (entry.contains("bone"))
      {
         slider.source = rig.findBone(entry.value("bone", ""));
         slider.property = bonePropertyNamed(entry.value("property", "")).value_or(BoneProperty::Rotate);
         slider.isSourceLocal = entry.value("local", false);
         slider.from = numberOr(entry, "from", 0);
         slider.to = numberOr(entry, "to", 0) * framesPerSecond;
         slider.framesPerUnit = numberOr(entry, "scale", 1) * framesPerSecond;
      }
      rig.sliders.push_back(std::move(slider));
   }
}

void writeSliders(const Rig& rig, Json& root)
{
   if (!root.contains(listName) && rig.sliders.empty())
   {
      return;
   }
   const auto original = entriesByName(root.value(listName, Json::array()));
   Json sliders = Json::array();
   for (const SliderConstraintData& slider : rig.sliders)
   {
      Json out = entryNamed(original, slider.name);
      const double frameMs = slider.played.frameMilliseconds;
      out["animation"] = slider.animation;
      writeIfChanged(out, "additive", slider.isAdditive, false);
      writeIfChanged(out, "loop", slider.isLooped, false);
      writeIfChanged(out, "mix", slider.setup.mix, 1.0);
      if (slider.isDrivenByBone())
      {
         out["bone"] = rig.bones[slider.source].name;
         out["property"] = bonePropertyName(slider.property);
         writeIfChanged(out, "local", slider.isSourceLocal, false);
         writeIfChanged(out, "from", slider.from, 0.0);
         writeIfChanged(out, "to", seconds(slider.to, frameMs), 0.0);
         writeIfChanged(out, "scale", seconds(slider.framesPerUnit, frameMs), 1.0);
         out.erase("time");
      }
      else
      {
         for (const char* driven : {"bone", "property", "local", "from", "to", "scale", "max"})
         {
            out.erase(driven);
         }
         writeIfChanged(out, "time", seconds(slider.setup.frame, frameMs), 0.0);
      }
      sliders.push_back(std::move(out));
   }
   root[listName] = sliders;
}
