#include "core/slider.h"

#include <algorithm>
#include <cmath>

#include "core/transform_constraint.h"

double sliderFrame(const SliderConstraintData& slider, double frame)
{
   const double duration = slider.played.lastKeyFrame();
   if (!slider.isLooped || (duration <= 0))
   {
      return std::max(0.0, frame);
   }
   const double wrapped = std::fmod(frame, duration);
   return (wrapped < 0) ? (wrapped + duration) : wrapped;
}

double drivenFrame(const SliderConstraintData& slider, const Affine& sourceWorld, const BoneLocal& sourceLocal)
{
   const double value = slider.isSourceLocal ? propertyValue(slider.property, sourceLocal) : propertyValue(slider.property, sourceWorld);
   return slider.to + ((value - slider.from) * slider.framesPerUnit);
}

void applySliderBones(const Rig& rig, const SliderConstraintData& slider, const SliderValue& value, Pose& pose)
{
   if (value.mix == 0)
   {
      return;
   }
   const double frame = sliderFrame(slider, value.frame);
   for (const auto& [bone, timelines] : slider.played.bones)
   {
      if (bone >= static_cast<int>(pose.bones.size()))
      {
         continue;
      }
      BoneLocal& local = pose.bones[bone];
      const BoneData& setup = rig.bones[bone];
      // Replacing starts from the setup pose, adding from where the bone is.
      const auto moved = [&](double current, double setupValue, double key)
      { return current + (((slider.isAdditive ? 0 : (setupValue - current)) + key) * value.mix); };
      if (const auto r = sampleKeys(timelines.rotate, frame))
      {
         local.rotation = moved(local.rotation, setup.rotation, *r);
      }
      if (const auto t = sampleKeys(timelines.translate, frame))
      {
         local.position = {moved(local.position.x, setup.position.x, t->x), moved(local.position.y, setup.position.y, t->y)};
      }
      if (const auto s = sampleKeys(timelines.scale, frame))
      {
         // Keys hold factors of the setup scale.
         local.scale = {
            moved(local.scale.x, setup.scale.x, setup.scale.x * (s->x - 1)), moved(local.scale.y, setup.scale.y, setup.scale.y * (s->y - 1))
         };
      }
      if (const auto s = sampleKeys(timelines.shear, frame))
      {
         local.shear = {moved(local.shear.x, setup.shear.x, s->x), moved(local.shear.y, setup.shear.y, s->y)};
      }
   }
}

void syncSliders(Rig& rig, const std::vector<Animation>& animations)
{
   for (SliderConstraintData& slider : rig.sliders)
   {
      const auto it = std::ranges::find(animations, slider.animation, &Animation::name);
      const Animation played = (it == animations.end()) ? Animation{} : *it;
      if (slider.played != played)
      {
         slider.played = played;
      }
   }
}
