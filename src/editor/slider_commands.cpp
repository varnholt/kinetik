#include "core/slider_edits.h"
#include "editor/editor.h"

// Sliders: animations that play on top of the others, by hand, by keys or by a bone.

void Editor::setSliderValue(int slider, const SliderValue& value)
{
   beginEdit("move slider");
   dragSlider(slider, value);
}

void Editor::dragSlider(int slider, const SliderValue& value)
{
   Animation* a = animation();
   if ((a != nullptr) && !isAutoKeyOn)
   {
      Pose changed = pose();
      changed.sliders[slider] = value;
      _pendingPose = std::move(changed);
      invalidateCurrentFrame();
      return;
   }
   const SliderValue setup = rig().sliders[slider].setup;
   if (a == nullptr)
   {
      _project->spine.rig.sliders[slider].setup = value;
      documentChanged();
      return;
   }
   const SliderValue before = pose().sliders[slider];
   SliderTimelines& timelines = a->sliders[slider];
   if (value.frame != before.frame)
   {
      setKeyHoldingBefore(timelines.frame, _frame, value.frame, setup.frame);
   }
   if (value.mix != before.mix)
   {
      setKeyHoldingBefore(timelines.mix, _frame, value.mix, setup.mix);
   }
   if (timelines.isEmpty())
   {
      a->sliders.erase(slider);
   }
   documentChanged();
}

void Editor::setSlider(int slider, const SliderConstraintData& data)
{
   edit("change slider", [&] { _project->spine.rig.sliders[slider] = data; });
}

int Editor::addSliderFor(const std::string& animation)
{
   int added = -1;
   editRig("add slider " + animation, [&] { added = addSlider(*_project, animation); });
   return added;
}

void Editor::deleteSlider(int slider)
{
   editRig("delete slider " + rig().sliders[slider].name, [&] { removeSlider(*_project, slider); });
}
