#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/animation.h"
#include "core/project.h"
#include "core/rig.h"

// Everything an edit can change.
struct DocumentSnapshot
{
   Rig rig;
   std::vector<Animation> animations;
   std::vector<SavedPose> poses;
   std::vector<MixSetup> mixSetups;
   PartImages images;
   LayerSource layerSource;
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
