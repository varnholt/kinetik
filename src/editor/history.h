#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/animation.h"
#include "core/project.h"
#include "core/rig.h"

// The project settings the artist changes: pixel conversion, export and reference sheet. Not the
// shown skin, which is a view, nor the timings, which follow the animations.
struct SettingsSnapshot
{
   friend bool operator==(const SettingsSnapshot&, const SettingsSnapshot&) = default;

   PixelSettings pixel;
   ExportSettings exports;
   ReferenceSettings reference;
};

// Everything an edit can change.
struct DocumentSnapshot
{
   Rig rig;
   std::vector<Animation> animations;
   std::vector<SavedPose> poses;
   std::vector<MixSetup> mixSetups;
   PartImages images;
   LayerSource layerSource;
   SettingsSnapshot settings;
   std::string label;
};

// Undo and redo over whole-document snapshots (the documents are small).
class History
{
public:
   void push(DocumentSnapshot before);
   std::optional<DocumentSnapshot> undo(DocumentSnapshot current);
   std::optional<DocumentSnapshot> redo(DocumentSnapshot current);
   void clear();
   // Changes every step, for what must stay as it is now in all of them (e.g. paths after a move).
   void changeEverySnapshot(const std::function<void(DocumentSnapshot&)>& change);

   bool canUndo() const
   {
      return !_undo.empty();
   }

   bool canRedo() const
   {
      return !_redo.empty();
   }

   const std::string& nextUndoLabel() const;

private:
   static constexpr size_t maxSteps = 300;
   std::vector<DocumentSnapshot> _undo;
   std::vector<DocumentSnapshot> _redo;
};
