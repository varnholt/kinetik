#pragma once

#include <string>

#include "editor/guides.h"
#include "editor/panel.h"

struct ImGuiWindow;

// A small card over the previews that leads through one guide: what to do now, with the control for it
// outlined. It goes on by itself when the step is done. While a dialog covers the stage, a strip at
// the top of the window says what to do instead.
class GuideCard : public Panel
{
public:
   static constexpr const char* windowName = "Guide";

   const char* title() const override
   {
      return windowName;
   }

   bool needsProject() const override
   {
      return false;
   }

   void start(Editor& editor, const guides::Guide& guide);

   const GuideWalk& walk() const
   {
      return _walk;
   }

   void draw(Editor& editor) override;

private:
   void drawCard(Editor& editor);
   void drawStep(Editor& editor);
   void drawEnding(Editor& editor);
   void drawStrip(const ImGuiWindow& dialog) const;

   GuideWalk _walk;
   bool _isPlaced = false;  // the card stays where the artist dragged it until the next guide
};
