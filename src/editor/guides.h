#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/animation.h"
#include "core/rig.h"
#include "editor/help_pages.h"

class Editor;

// The things people want to do that Kinetik can show them step by step, on their own character.
namespace guides
{
// How things were when a step began; a step is done once the right thing differs from it.
struct Before
{
   Rig rig;
   std::vector<Animation> animations;
   int frame = 0;
   int finishedExports = 0;
};

Before noteState(Editor& editor);

struct Step
{
   // When the guide goes on to the next step.
   enum class Leaves
   {
      WhenDone,
      WhenAsked  // the artist tries until it looks right, then presses Next
   };

   // A button on the card that does part of the work, for people without their own files at hand.
   struct Shortcut
   {
      std::string label;
      std::function<void(Editor&)> run;
   };

   // What to do in the window the step opens; it covers the card.
   struct InDialog
   {
      const char* windowName = nullptr;
      std::string text;
   };

   std::string title;
   std::string text;
   InDialog inDialog;
   std::vector<std::string> marks;  // the controls to outline, see guide_marks
   const char* panel = nullptr;     // brought to the front when the step begins
   std::function<bool(const Before&, Editor&)> isDone;
   Leaves leaves = Leaves::WhenDone;
   std::function<bool(Editor&)> isNeedless;  // passed over if this holds when its turn comes
   Shortcut shortcut;
};

struct Guide
{
   // What the guide works on.
   enum class Opens
   {
      Nothing,       // the open character, or the ninja if none is open
      Ninja,         // always the ninja, so the words fit what is on the screen
      NewCharacter,  // an empty one
   };

   std::string id;
   std::string group;
   std::string name;
   std::string about;
   std::string icon;
   Opens opens = Opens::Nothing;
   std::vector<Step> steps;
   std::string ending;  // what the artist has now, and what to do next
   HelpPage page;       // where to read more
};

// Every guide; those of one group next to each other.
const std::vector<Guide>& all();

// The guide with this id, or null.
const Guide* find(std::string_view id);

// The guide's name in the command palette.
std::string commandName(const Guide& guide);
}  // namespace guides

// The steps of one guide as the artist goes through them: which one it is, whether it is done and
// what comes next. Draws nothing.
class GuideWalk
{
public:
   void start(Editor& editor, const guides::Guide& guide);
   void stop();

   // True from start() until stop(), also while the ending is shown.
   bool isRunning() const
   {
      return _guide != nullptr;
   }

   // All steps are behind: the ending is shown.
   bool isFinished() const;

   const guides::Guide& guide() const
   {
      return *_guide;
   }

   const guides::Step& step() const
   {
      return _guide->steps[_step];
   }

   int stepNumber() const
   {
      return static_cast<int>(_step) + 1;
   }

   bool isStepDone(Editor& editor) const;
   // Goes on, whether the step is done or skipped.
   void next(Editor& editor);
   // Goes on if the step is done and does not wait for the artist.
   void followArtist(Editor& editor);

private:
   void enter(Editor& editor, size_t step);

   const guides::Guide* _guide = nullptr;
   size_t _step = 0;
   guides::Before _before;
};
