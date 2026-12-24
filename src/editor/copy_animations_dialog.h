#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/project.h"
#include "core/retarget.h"
#include "editor/character_pane.h"
#include "editor/panel.h"
#include "editor/texture.h"

class Editor;

// The Copy animations dialog: pick another character, tick its animations, check how its bones
// match this character's, watch both play side by side, and copy the animations over in one step.
class CopyAnimationsDialog : public Panel
{
public:
   static constexpr const char* windowName = "Copy animations from another character";

   const char* title() const override
   {
      return windowName;
   }

   CopyAnimationsDialog();

   // Opens the dialog; with a project or Spine skeleton, loads that character at once.
   void open(const std::filesystem::path& character = {});

   void draw(Editor& editor) override;

private:
   // A character shown in a pane: its picture and the frame it shows.
   struct CharacterView
   {
      Texture texture{Texture::Filter::Smooth};
      int shownFrame = -1;
      bool isStale = true;
   };

   void loadSource(const std::filesystem::path& path);
   void matchIfNeeded(Editor& editor);
   void transferIfNeeded(Editor& editor);
   void close();

   void drawSource();
   void drawEmptyState();
   void drawCharacters(Editor& editor, float height);
   void drawSourcePane(ImVec2 size);
   void drawTargetPane(Editor& editor, ImVec2 size);
   void drawPlayback();
   void drawNotes();
   void drawAnimations(Editor& editor);
   void drawBones(Editor& editor);
   void drawButtons(Editor& editor);

   void advancePlayback();
   void apply(Editor& editor);

   std::vector<Animation> chosenAnimations() const;
   const Animation* previewedSource() const;
   const Animation* previewedTransfer() const;
   int shownFrame() const;

   bool _openRequested = false;
   std::filesystem::path _requestedPath;
   char _path[1024] = {};  // typed path where the system has no file dialog

   std::optional<Project> _source;
   std::string _sourceName;
   std::string _message;
   std::vector<char> _isChosen;  // by source animation

   BoneMapping _mapping;
   std::optional<bool> _mirrorChoice;  // set by the artist; else read from the drawings
   bool _isMappingStale = true;
   std::optional<int> _pickedBone;  // a bone of this character waiting for its match
   RetargetResult _result;
   bool _isResultStale = true;

   int _previewed = 0;  // source animation shown in the panes
   double _shownSeconds = 0;
   bool _isPlaying = true;

   CharacterView _sourceView;
   CharacterView _targetView;
};
