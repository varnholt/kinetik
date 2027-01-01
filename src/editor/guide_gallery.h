#pragma once

#include "editor/panel.h"

// The "Show me how" window: the things people want to do, and the tutorials to read. Picking one
// starts its guide.
class GuideGallery : public Panel
{
public:
   static constexpr const char* windowName = "Show me how";

   const char* title() const override
   {
      return windowName;
   }

   bool needsProject() const override
   {
      return false;
   }

   void open()
   {
      _openRequested = true;
   }

   void draw(Editor& editor) override;

private:
   bool _openRequested = false;
};
