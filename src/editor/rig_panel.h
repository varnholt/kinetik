#pragma once

#include <string>
#include <vector>

#include "editor/panel.h"

class Editor;
struct Mesh;

// Rig mode's panel: add images, the picked part's name, parent, hand or foot switch and delete,
// whether the part bends (its mesh and weights), the parts in draw order (drag to reorder) and
// the skeleton (drag a bone onto another to attach it).
class RigPanel : public Panel
{
public:
   const char* title() const override
   {
      return windowName;
   }

   DockPlace dockPlace() const override
   {
      return DockPlace::Left;
   }

   static constexpr const char* windowName = "Rig";

   void draw(Editor& editor) override;

   // Puts the cursor in the picked part's name field.
   void startRename()
   {
      _isRenameRequested = true;
   }

private:
   void drawIntro(Editor& editor);
   void drawActions(Editor& editor);
   void drawPartList(Editor& editor);
   void drawPartRow(Editor& editor, int slot);
   void drawSkeleton(Editor& editor);
   void drawBoneNode(Editor& editor, int bone);
   void drawSelection(Editor& editor);
   void drawNameField(Editor& editor, int bone);
   void drawParentChoice(Editor& editor, int bone);
   void drawRootPosition(Editor& editor, int root);
   void drawLimbSwitch(Editor& editor, int bone);
   void drawBend(Editor& editor);
   void drawDetail(Editor& editor, const Mesh& mesh);
   void drawCutAgainQuestion(Editor& editor);
   void drawMeshBones(Editor& editor, const Mesh& mesh);
   void drawTypedWeight(Editor& editor, const Mesh& mesh, const std::vector<int>& points, int bone, float rightSpace);
   void drawAddMeshBone(Editor& editor, const std::vector<int>& bound);
   void drawMeshTools(Editor& editor);
   void drawWeightBrush(Editor& editor);
   void attach(Editor& editor, int bone, int parent);

   bool _isRenameRequested = false;
   bool _isRootHeld = false;       // the root's Position is being dragged or typed
   bool _isDetailHeld = false;     // the Detail slider is being dragged
   bool _isCutAgainAsked = false;  // the Detail slider let go on a hand-made mesh
   std::string _name;
   std::string _nameOf;  // the bone `_name` was filled from, so a new pick refills it
};
