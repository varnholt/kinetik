#include "core/slider.h"

#include <algorithm>
#include <cmath>

#include "core/bone_transform.h"
#include "core/transform_constraint.h"

namespace
{
// Mixes the values `keyed` has keys for from `current` towards `sampled`.
template <typename Keyed, typename Values>
void mixKeyed(const Keyed& keyed, Values& current, const Values& sampled, double mix)
{
   for (const auto& [index, keys] : keyed)
   {
      if ((index >= 0) && (index < static_cast<int>(current.size())))
      {
         current[index] = interpolate(current[index], sampled[index], mix);
      }
   }
}

// What the slider's animation does to slots: fading where it can, switching where it cannot.
void applyPictures(const Rig& rig, const SliderConstraintData& slider, const SliderValue& value, Pose& pose)
{
   const Animation& played = slider.played;
   const Pose sampled = samplePose(rig, played, sliderFrame(slider, value.frame));
   for (const auto& [slot, keys] : played.attachments)
   {
      if (slot < static_cast<int>(pose.attachments.size()))
      {
         pose.attachments[slot] = sampled.attachments[slot];
      }
   }
   mixKeyed(played.colors, pose.colors, sampled.colors, value.mix);
   for (const auto& [slot, keys] : played.darkColors)
   {
      if ((slot < static_cast<int>(pose.darkColors.size())) && pose.darkColors[slot] && sampled.darkColors[slot])
      {
         pose.darkColors[slot] = interpolate(*pose.darkColors[slot], *sampled.darkColors[slot], value.mix);
      }
   }
   if (!played.drawOrder.empty())
   {
      pose.drawOrder = sampled.drawOrder;
   }
   for (const auto& [target, offsets] : sampled.deforms)
   {
      VertexOffsets& current = pose.deforms[target];
      current.resize(std::max(current.size(), offsets.size()));
      for (size_t i = 0; i < offsets.size(); ++i)
      {
         const Vec2 change = slider.isAdditive ? offsets[i] : (offsets[i] - current[i]);
         current[i] = current[i] + (change * value.mix);
      }
   }
   for (const auto& [target, image] : sampled.sequenceIndices)
   {
      pose.sequenceIndices[target] = image;
   }
}
}  // namespace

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
   const Animation& played = slider.played;
   if (played.ik.empty() && played.paths.empty() && played.transforms.empty() && played.sliders.empty())
   {
      return;
   }
   const Pose sampled = samplePose(rig, played, frame);
   mixKeyed(played.ik, pose.ik, sampled.ik, value.mix);
   mixKeyed(played.paths, pose.paths, sampled.paths, value.mix);
   mixKeyed(played.transforms, pose.transforms, sampled.transforms, value.mix);
   mixKeyed(played.sliders, pose.sliders, sampled.sliders, value.mix);
}

Pose withSliderPictures(const Rig& rig, const Pose& pose, const WorldPose& world)
{
   Pose shown = pose;
   for (const ConstraintStep& step : rig.constraintSolveOrder())
   {
      if (step.kind != ConstraintStep::Kind::Slider)
      {
         continue;
      }
      const size_t index = static_cast<size_t>(step.index);
      const SliderConstraintData& slider = rig.sliders[index];
      SliderValue value = (index < pose.sliders.size()) ? pose.sliders[index] : slider.setup;
      if (slider.isDrivenByBone())
      {
         const int parent = rig.bones[slider.source].parent;
         const Affine parentWorld = (parent >= 0) ? world.bones[parent] : Affine{};
         const Affine& source = world.bones[slider.source];
         value.frame = drivenFrame(slider, source, boneLocalFromWorld(rig.bones[slider.source].transform, parentWorld, source));
      }
      if (value.mix != 0)
      {
         applyPictures(rig, slider, value, shown);
      }
   }
   return shown;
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
