#include <ranges>

#include "editor/editor.h"

namespace
{
constexpr double stretchFactor = 2.0;
}  // namespace

// The dopesheet's commands. They act on the keys selected in the timeline and are registered
// before the frame and pose commands that share their shortcuts, so those still work when no
// key is selected.
void Editor::registerKeyCommands()
{
   auto hasAnimation = [this] { return animation() != nullptr; };
   auto hasSelectedKeys = [this] { return (animation() != nullptr) && !selectedKeys.empty(); };
   auto moveBy = [this](int frames)
   { edit("move keys", [this, frames] { selectedKeys = moveSelectedKeys(*animation(), selectedKeys, frames); }); };
   auto canOffsetCycle = [this] { return (animation() != nullptr) && !selectedKeys.empty() && (animation()->loopMode == LoopMode::Loop); };
   // Shifts whole rows, so a limb's motion starts later or earlier in the cycle.
   auto offsetCycleBy = [this](int frames)
   {
      edit(
         "offset cycle",
         [this, frames] { selectedKeys = moveSelectedKeys(*animation(), keysOfSelectedChannels(*animation(), selectedKeys), frames); }
      );
   };
   // Retimes around the first selected key, so the selection keeps its start.
   auto scaleBy = [this](double factor)
   {
      const int first = std::ranges::min(selectedKeys, {}, &KeyRef::frame).frame;
      edit("scale key timing", [this, first, factor] { selectedKeys = scaleKeyTiming(*animation(), selectedKeys, first, factor); });
   };

   addCommand(
      "Select all keys",
      "Ctrl+A",
      ImGuiMod_Ctrl | ImGuiKey_A,
      [this]
      {
         const std::vector<KeyRef> keys = allKeys(*animation());
         selectedKeys = KeySelection(keys.begin(), keys.end());
      },
      hasAnimation,
      CommandContext::Animating
   );
   addCommand(
      "Deselect keys",
      "Ctrl+Shift+A",
      ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_A,
      [this] { selectedKeys.clear(); },
      hasSelectedKeys,
      CommandContext::Animating
   );
   addCommand("Select the keys on this frame", "", 0, [this] { selectedKeys = keysOnFrame(*animation(), _frame); }, hasAnimation);
   addCommand(
      "Copy keys",
      "Ctrl+C",
      ImGuiMod_Ctrl | ImGuiKey_C,
      [this]
      {
         clipboardKeys = copyKeys(*animation(), selectedKeys);
         clipboardPose.reset();
         showStatus("Keys copied: Ctrl+V pastes them on the current frame");
      },
      hasSelectedKeys,
      CommandContext::Animating,
      "Copy pose"
   );
   addCommand(
      "Paste keys",
      "Ctrl+V",
      ImGuiMod_Ctrl | ImGuiKey_V,
      [this]
      {
         const std::optional<int> bone = (_selectedBone >= 0) ? std::optional<int>(_selectedBone) : std::nullopt;
         edit("paste keys", [this, bone] { selectedKeys = pasteKeys(*animation(), *clipboardKeys, _frame, bone); });
      },
      [this] { return (animation() != nullptr) && clipboardKeys.has_value(); },
      CommandContext::Animating,
      "Paste pose (keys it)"
   );
   addCommand(
      "Delete selected keys",
      "Delete",
      ImGuiKey_Delete,
      [this]
      {
         edit("delete keys", [this] { deleteKeys(*animation(), selectedKeys); });
         selectedKeys.clear();
      },
      hasSelectedKeys,
      CommandContext::Animating,
      "Delete keys on this frame"
   );
   addCommand(
      "Move selected keys a frame earlier",
      "Alt+,",
      ImGuiMod_Alt | ImGuiKey_Comma,
      [moveBy] { moveBy(-1); },
      hasSelectedKeys,
      CommandContext::Animating
   );
   addCommand(
      "Move selected keys a frame later",
      "Alt+.",
      ImGuiMod_Alt | ImGuiKey_Period,
      [moveBy] { moveBy(1); },
      hasSelectedKeys,
      CommandContext::Animating
   );
   addCommand(
      "Offset cycle of the selected rows a frame earlier",
      "Alt+Shift+,",
      ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_Comma,
      [offsetCycleBy] { offsetCycleBy(-1); },
      canOffsetCycle,
      CommandContext::Animating
   );
   addCommand(
      "Offset cycle of the selected rows a frame later",
      "Alt+Shift+.",
      ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_Period,
      [offsetCycleBy] { offsetCycleBy(1); },
      canOffsetCycle,
      CommandContext::Animating
   );
   addCommand("Stretch timing of selected keys (slower)", "", 0, [scaleBy] { scaleBy(stretchFactor); }, hasSelectedKeys);
   addCommand("Squash timing of selected keys (faster)", "", 0, [scaleBy] { scaleBy(1.0 / stretchFactor); }, hasSelectedKeys);
}
