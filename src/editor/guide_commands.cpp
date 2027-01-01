#include <algorithm>

#include "editor/editor.h"
#include "editor/guide_card.h"
#include "editor/guide_gallery.h"
#include "editor/guides.h"

// "Show me how": the list of guides, and starting one on the character it needs.

void Editor::registerGuideCommands()
{
   auto always = [] { return true; };
   addCommand("Show me how...", "F1", ImGuiKey_F1, [this] { openGuides(); }, always);
   for (const guides::Guide& guide : guides::all())
   {
      addCommand(guides::commandName(guide), "", 0, [this, &guide] { startGuide(guide); }, always);
   }
}

void Editor::openGuides()
{
   _guideGallery->open();
}

void Editor::startGuide(const guides::Guide& guide)
{
   using Opens = guides::Guide::Opens;
   if (guide.opens == Opens::NewCharacter)
   {
      closeProjectThen(
         [this, &guide]
         {
            newCharacter();
            _guideCard->start(*this, guide);
         }
      );
      return;
   }
   if ((guide.opens == Opens::Nothing) && hasProject())
   {
      _guideCard->start(*this, guide);
      return;
   }
   const auto ninja = std::ranges::find(examples(), "ninja", &Example::name);
   if (ninja == examples().end())
   {
      showError("The ninja example is missing next to Kinetik: open a character first");
      return;
   }
   closeProjectThen(
      [this, &guide, example = *ninja]
      {
         openExample(example);
         _guideCard->start(*this, guide);
      }
   );
}
