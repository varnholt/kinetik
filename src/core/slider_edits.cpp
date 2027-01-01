#include "core/slider_edits.h"

#include <algorithm>
#include <map>

#include "core/rig_building.h"
#include "core/slider.h"
#include "core/transform_constraint.h"

namespace
{
// How far a property moves to run the whole animation.
double defaultRange(BoneProperty property)
{
   switch (property)
   {
      case BoneProperty::X:
      case BoneProperty::Y:
         return 100;
      case BoneProperty::ScaleX:
      case BoneProperty::ScaleY:
         return 1;
      default:
         return 90;
   }
}
}  // namespace

int addSlider(Project& project, const std::string& animation)
{
   Rig& rig = project.spine.rig;
   SliderConstraintData slider;
   slider.name = uniqueName(animation, [&rig](const std::string& name) { return rig.findSlider(name) >= 0; });
   slider.animation = animation;
   slider.order = rig.nextConstraintOrder();
   rig.sliders.push_back(slider);
   syncSliders(rig, project.spine.animations);
   for (SavedPose& saved : project.poses)
   {
      if (saved.pose.sliders.size() + 1 == rig.sliders.size())
      {
         saved.pose.sliders.push_back(slider.setup);
      }
   }
   return static_cast<int>(rig.sliders.size()) - 1;
}

void removeSlider(Project& project, int slider)
{
   std::vector<SliderConstraintData>& sliders = project.spine.rig.sliders;
   sliders.erase(sliders.begin() + slider);
   for (Animation& animation : project.spine.animations)
   {
      std::map<int, SliderTimelines> kept;
      for (const auto& [index, timelines] : animation.sliders)
      {
         if (index != slider)
         {
            kept[(index > slider) ? (index - 1) : index] = timelines;
         }
      }
      animation.sliders = std::move(kept);
   }
   for (SavedPose& saved : project.poses)
   {
      if (slider < static_cast<int>(saved.pose.sliders.size()))
      {
         saved.pose.sliders.erase(saved.pose.sliders.begin() + slider);
      }
   }
}

void removeSlidersOf(Project& project, const std::string& animation)
{
   for (int i = static_cast<int>(project.spine.rig.sliders.size()) - 1; i >= 0; --i)
   {
      if (project.spine.rig.sliders[i].animation == animation)
      {
         removeSlider(project, i);
      }
   }
}

void detachSlidersFromBone(Project& project, int bone)
{
   for (SliderConstraintData& slider : project.spine.rig.sliders)
   {
      if (slider.source == bone)
      {
         slider.source = -1;
      }
   }
}

void renumberSliderBones(Rig& rig, const std::vector<int>& newIndex)
{
   for (SliderConstraintData& slider : rig.sliders)
   {
      slider.source = slider.isDrivenByBone() ? newIndex[slider.source] : -1;
   }
}

void driveSlider(SliderConstraintData& slider, const Rig& rig, int bone, BoneProperty property)
{
   slider.source = bone;
   if (bone < 0)
   {
      return;
   }
   slider.property = property;
   slider.isSourceLocal = true;
   slider.from = propertyValue(property, setupPose(rig).bones[bone]);
   slider.to = 0;
   slider.framesPerUnit = std::max(1, slider.played.lastKeyFrame()) / defaultRange(property);
}
