#include "io/mix_setup_json.h"

#include <algorithm>
#include <optional>

namespace
{
using Json = nlohmann::ordered_json;

constexpr double defaultSpeed = 1.0;
constexpr double defaultStrength = 1.0;
constexpr double defaultMixSeconds = 0.2;

Json trackToJson(const MixTrack& track, const std::vector<Animation>& animations)
{
   Json steps = Json::array();
   for (const MixStep& step : track.steps)
   {
      if ((step.animation >= 0) && (step.animation < static_cast<int>(animations.size())))
      {
         steps.push_back(Json{{"animation", animations[step.animation].name}, {"mix", step.mixSeconds}});
      }
   }
   return Json{{"strength", track.alpha}, {"steps", steps}};
}

std::optional<MixStep> stepFromJson(const Json& json, const std::vector<Animation>& animations)
{
   const std::string name = json.value("animation", "");
   const auto it = std::ranges::find(animations, name, &Animation::name);
   if (it == animations.end())
   {
      return std::nullopt;
   }
   return MixStep{static_cast<int>(it - animations.begin()), json.value("mix", defaultMixSeconds)};
}

MixTrack trackFromJson(const Json& json, const std::vector<Animation>& animations)
{
   MixTrack track;
   track.alpha = json.value("strength", defaultStrength);
   for (const Json& step : json.value("steps", Json::array()))
   {
      if (!step.is_object())
      {
         continue;
      }
      if (const auto loaded = stepFromJson(step, animations))
      {
         track.steps.push_back(*loaded);
      }
   }
   return track;
}
}  // namespace

nlohmann::ordered_json mixSetupsToJson(const std::vector<MixSetup>& mixes, const std::vector<Animation>& animations)
{
   Json out = Json::array();
   for (const MixSetup& mix : mixes)
   {
      Json tracks = Json::array();
      for (const MixTrack& track : mix.tracks)
      {
         tracks.push_back(trackToJson(track, animations));
      }
      out.push_back(Json{{"name", mix.name}, {"speed", mix.speed}, {"tracks", tracks}});
   }
   return out;
}

std::vector<MixSetup> mixSetupsFromJson(const nlohmann::ordered_json& json, const std::vector<Animation>& animations)
{
   std::vector<MixSetup> mixes;
   if (!json.is_array())
   {
      return mixes;
   }
   for (const Json& entry : json)
   {
      if (!entry.is_object())
      {
         continue;
      }
      MixSetup mix;
      mix.name = entry.value("name", "");
      mix.speed = entry.value("speed", defaultSpeed);
      for (const Json& track : entry.value("tracks", Json::array()))
      {
         if (!track.is_object())
         {
            continue;
         }
         MixTrack loaded = trackFromJson(track, animations);
         if (!loaded.steps.empty())
         {
            mix.tracks.push_back(loaded);
         }
      }
      mixes.push_back(mix);
   }
   return mixes;
}
