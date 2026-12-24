#pragma once

class Editor;

// The commands of follow-through, which the Properties panel's buttons run too.
namespace swayCommand
{
constexpr const char* add = "Sway: this bone and the bones below it swing behind and settle";
constexpr const char* remove = "Stop the sway of this bone and the bones below it";
constexpr const char* bake = "Bake the sway to keys";
}  // namespace swayCommand

// The Properties panel's Sway section for the selected bone: one button to make a strand of hair,
// cloth or a tail sway, then a few styles and plain sliders.
class SwayProperties
{
public:
   void draw(Editor& editor);

private:
   void drawStart(Editor& editor, int bone);
   // Buttons that select each swaying strand below a bone that does not sway itself.
   void drawStrandsBelow(Editor& editor, int bone);
   void drawStyles(Editor& editor, int bone);
   void drawSliders(Editor& editor, int bone);
   void drawActions(Editor& editor);

   bool _isDragging = false;  // a slider drag has recorded its undo step
};
