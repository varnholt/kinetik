#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "core/animation_mixer.h"
#include "core/smooth_frames.h"
#include "editor/panel.h"
#include "editor/texture.h"

class Editor;

// Plays animations together as a game would: one after another with a crossfade, and on
// several tracks at once. Each mix is a tab saved with the project; changes to it are undoable.
// It never changes the animations themselves.
class PreviewPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Right;
   }

   static constexpr const char* windowName = "Mix preview";

   void draw(Editor& editor) override;

   // Adds a mix of `tracks`, shows it paused at `seconds` and brings the panel to the front.
   void show(Editor& editor, const std::vector<MixTrack>& tracks, double seconds);

private:
   // The selected mix; while the project has none, a draft that plays the selected animation.
   MixSetup shownMix(Editor& editor) const;
   // The selected mix in the project, which keeps the draft once it is first changed.
   MixSetup& storedMix(Editor& editor);
   // Changes the shown mix in one undoable step.
   void changeMix(Editor& editor, const char* label, const std::function<void(MixSetup&)>& change);
   // Changes the shown mix from the last item (a drag or a text field): one undo step per gesture.
   void dragMix(Editor& editor, bool isChanged, const char* label, const std::function<void(MixSetup&)>& change);

   void drawMixTabs(Editor& editor);
   void drawMixMenu(Editor& editor, size_t index);
   void addMix(Editor& editor, const MixSetup& mix);
   void deleteMix(Editor& editor, size_t index);
   void drawTransport(Editor& editor, const MixSetup& mix);
   void drawStage(Editor& editor, const MixSetup& mix, float height);
   void renderStageWhenChanged(Editor& editor, const MixSetup& mix, ImVec2 area, bool isPixelArt);
   // A canvas at the art's own size that fits every frame of the mix's animations; framed anew
   // when the mix or the character changes.
   const SmoothFraming& artFraming(Editor& editor, const MixSetup& mix);
   // The smooth canvas of the mix at the size of `area`.
   SmoothFraming fittedFraming(Editor& editor, const MixSetup& mix, ImVec2 area);
   void drawTracks(Editor& editor, const MixSetup& mix);
   void drawTrack(Editor& editor, const MixTrack& track, size_t index);
   void saveGif(Editor& editor, const MixSetup& mix);
   void advance(Editor& editor, const MixSetup& mix);
   // The pose of `mix` at the current time, the sway carried on from the poses shown before.
   Pose mixPose(Editor& editor, const MixSetup& mix);

   size_t _selectedMix = 0;
   bool _isTabSelectRequested = false;
   bool _isDragRecorded = false;  // the current drag already has its undo step
   std::array<char, 128> _nameText{};
   double _seconds = 0;
   bool _isPlaying = false;
   Texture _sprite{Texture::Filter::Pixelated};
   Texture _smoothArt;

   // Plays the mix shown, with its sway, until the mix or the character changes or it starts over.
   std::optional<MixPlayer> _player;
   std::vector<MixTrack> _playerTracks;
   uint64_t _playerRevision = 0;

   // What the stage was last rendered for: the mix, its time, the edit, the skin, the kind of art,
   // the sprite cell and the size of the stage.
   struct StageKey
   {
      MixSetup mix;
      double seconds = -1;
      uint64_t revision = 0;
      int skin = -1;
      bool isPixelArt = false;
      CellLayout cell;
      int width = 0;
      int height = 0;
      bool operator==(const StageKey&) const = default;
   };
   StageKey _renderedFor;
   bool _isDraftShown = false;

   // What the smooth canvas was framed for: the animations played, the skin and the edit.
   struct FramingKey
   {
      std::vector<int> animations;
      int skin = -1;
      uint64_t revision = 0;
      bool operator==(const FramingKey&) const = default;
   };
   FramingKey _framedFor;
   SmoothFraming _artFraming;  // at the art's own size
   float _tracksHeight = 0;    // of the track controls, last frame
};
