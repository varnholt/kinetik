#include "editor/rig_stage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/clipping.h"
#include "core/mesh_binding.h"
#include "core/rasterizer.h"
#include "core/rig_building.h"
#include "editor/editor.h"
#include "editor/opengl.h"
#include "editor/theme.h"

namespace
{
constexpr uint8_t pickAlpha = 40;  // fainter pixels count as empty when picking a part
constexpr float boneHitDistance = 7.0f;
constexpr float handleHitRadius = 10.0f;
constexpr float smallestJointReach = 6.0f;
constexpr float smallestTipReach = 4.0f;
constexpr float jointReachShare = 1.0f / 3.0f;  // of the bone's length on screen
constexpr float tipReachShare = 1.0f / 5.0f;    // less than the joint, which is dragged far more often
constexpr float pivotRadius = 7.0f;
constexpr float pivotCrossSize = 11.0f;
constexpr float tipRadius = 5.0f;
constexpr float boneWidth = 2.0f;
constexpr float selectedBoneWidth = 3.0f;
constexpr float jointRadius = 3.0f;
constexpr float outlineWidth = 1.5f;
constexpr float selectedOutlineWidth = 2.0f;
constexpr float targetRingRadius = 9.0f;
constexpr float targetRingWidth = 2.5f;
constexpr float rootCrossHalfSize = 8.0f;
constexpr float minimumBonePixels = 6.0f;  // shorter drags are clicks, not bones
constexpr float hintOffset = 16.0f;
constexpr float hintPadding = 6.0f;
constexpr float rigBoneShare = 0.85f;  // bones a little fainter than on the animation stage
constexpr float hoverOutlineAlpha = 0.43f;

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
   const ImVec2 ab{b.x - a.x, b.y - a.y};
   const float lengthSquared = (ab.x * ab.x) + (ab.y * ab.y);
   const float t = (lengthSquared > 0) ? std::clamp((((p.x - a.x) * ab.x) + ((p.y - a.y) * ab.y)) / lengthSquared, 0.0f, 1.0f) : 0.0f;
   return std::hypot(a.x + (ab.x * t) - p.x, a.y + (ab.y * t) - p.y);
}

float distance(ImVec2 a, ImVec2 b)
{
   return std::hypot(a.x - b.x, a.y - b.y);
}

HandleReach reachOf(const Rig& rig, const WorldPose& world, const StageView& stage, int bone)
{
   const ImVec2 joint = stage.toScreen(world.origin(bone));
   const ImVec2 tip = stage.toScreen(world.tip(bone, rig.bones[bone].length));
   return handleReach(distance(joint, tip) / theme::px(1.0f));
}

// The image a slot of the pose shows in `skin`, or null.
const RegionAttachment* shownAttachment(const Rig& rig, const Pose& pose, int slot, int skin)
{
   const AttachmentName& name = pose.attachments[slot];
   return name ? rig.resolveAttachment(slot, *name, skin) : nullptr;
}

// The screen corners of a part's image, clockwise from its top-left.
std::array<ImVec2, 4> imageCorners(const StageView& stage, const Affine& imageToCanvas, const Image& image)
{
   const double w = image.width;
   const double h = image.height;
   std::array<ImVec2, 4> corners;
   const std::array<Vec2, 4> points{Vec2{0, 0}, Vec2{w, 0}, Vec2{w, h}, Vec2{0, h}};
   for (size_t i = 0; i < points.size(); ++i)
   {
      const Vec2 canvas = imageToCanvas.apply(points[i]);
      corners[i] = {stage.origin.x + static_cast<float>(canvas.x) * stage.zoom, stage.origin.y + static_cast<float>(canvas.y) * stage.zoom};
   }
   return corners;
}

// A bone that belongs to a part carries the part's name.
bool hasOwnPart(const Rig& rig, int bone)
{
   const int slot = rig.findSlot(rig.bones[bone].name);
   return (slot >= 0) && (rig.slots[slot].bone == bone);
}

// A mesh part's points on the screen, as the pose shown bends and pushes them.
std::vector<ImVec2>
meshOnScreen(Editor& editor, const StageView& stage, const WorldPose& world, int slot, const RegionAttachment& attachment)
{
   const Rig& rig = editor.rig();
   const VertexOffsets offsets = poseDeformOf(rig, editor.pose(), slot, editor.shownSkin(), attachment);
   std::vector<ImVec2> screen;
   for (const Vec2& p : meshWorldPoints(*attachment.mesh, world, offsets))
   {
      screen.push_back(stage.toScreen(p));
   }
   return screen;
}

// Screen triangles of a part (y down on screen), with the image spots they show.
std::vector<TexturedTriangle>
pictureTriangles(const std::vector<ImVec2>& points, const std::vector<Vec2>& uvs, const std::vector<int>& triangles)
{
   std::vector<TexturedTriangle> result;
   for (size_t t = 0; (t + 2) < triangles.size(); t += 3)
   {
      TexturedTriangle triangle;
      for (size_t corner = 0; corner < 3; ++corner)
      {
         const int point = triangles[t + corner];
         triangle[corner] = {{points[point].x, points[point].y}, uvs[point]};
      }
      result.push_back(triangle);
   }
   return result;
}

void drawTriangles(ImDrawList* draw, ImTextureID texture, const std::vector<TexturedTriangle>& triangles)
{
   if (triangles.empty())
   {
      return;
   }
   const int count = static_cast<int>(triangles.size()) * 3;
   draw->PushTextureID(texture);
   draw->PrimReserve(count, count);
   for (const TexturedTriangle& triangle : triangles)
   {
      for (const TexturedPoint& point : triangle)
      {
         draw->PrimWriteIdx(static_cast<ImDrawIdx>(draw->_VtxCurrentIdx));
         draw->PrimWriteVtx(
            {static_cast<float>(point.position.x), static_cast<float>(point.position.y)},
            {static_cast<float>(point.uv.x), static_cast<float>(point.uv.y)},
            IM_COL32_WHITE
         );
      }
   }
   draw->PopTextureID();
}

// Per slot: the screen outline of the mask that clips its part on this pose, or none.
std::vector<std::vector<Vec2>> screenClips(const Rig& rig, const Pose& pose, const WorldPose& world, const StageView& stage)
{
   const DrawOrder order = completeDrawOrder(pose.drawOrder, static_cast<int>(rig.slots.size()));
   const std::vector<std::vector<Vec2>> outlines = clipOutlines(rig, pose, world, order);
   std::vector<std::vector<Vec2>> bySlot(rig.slots.size());
   for (size_t i = 0; i < order.size(); ++i)
   {
      for (const Vec2& p : outlines[i])
      {
         const ImVec2 screen = stage.toScreen(p);
         bySlot[order[i]].push_back({screen.x, screen.y});
      }
   }
   return bySlot;
}

void drawHint(ImDrawList* draw, ImVec2 at, const std::string& text, const ImVec4& color)
{
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const float padding = theme::px(hintPadding);
   const float width = size.x + (padding * 2);
   // Right of the mouse, or left of it where the stage ends.
   const bool fitsRight = (at.x + theme::px(hintOffset) + width) <= draw->GetClipRectMax().x;
   const ImVec2 min{fitsRight ? (at.x + theme::px(hintOffset)) : (at.x - theme::px(hintOffset) - width), at.y + theme::px(hintOffset)};
   const ImVec2 max{min.x + width, min.y + size.y + (padding * 2)};
   draw->AddRectFilled(min, max, theme::color(theme::colors().panelBackground, 0.95f), theme::px(4));
   draw->AddRect(min, max, theme::color(color, 0.6f), theme::px(4));
   draw->AddText({min.x + padding, min.y + padding}, theme::color(color), text.c_str());
}

// Lays the next pictures on as `blend` says, with the blend functions Spine's runtimes use for
// pictures that are not premultiplied, so a glow looks in Rig mode as it does when animating.
void blendPicturesAs(const ImDrawList*, const ImDrawCmd* command)
{
   switch (static_cast<BlendMode>(reinterpret_cast<intptr_t>(command->UserCallbackData)))
   {
      case BlendMode::Normal:
         glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
         break;
      case BlendMode::Additive:
         glBlendFunc(GL_SRC_ALPHA, GL_ONE);
         break;
      case BlendMode::Multiply:
         glBlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA);
         break;
      case BlendMode::Screen:
         glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
         break;
   }
}
}  // namespace

HandleReach handleReach(float boneLength)
{
   if (boneLength <= 0)
   {
      return {handleHitRadius, 0};  // no end to drag, so the joint has the room for itself
   }
   return {
      std::clamp(boneLength * jointReachShare, smallestJointReach, handleHitRadius),
      std::clamp(boneLength * tipReachShare, smallestTipReach, handleHitRadius)
   };
}

ImVec2 StageView::toScreen(Vec2 rigPoint) const
{
   const Vec2 c = view.apply(rigPoint);
   return {origin.x + static_cast<float>(c.x) * zoom, origin.y + static_cast<float>(c.y) * zoom};
}

Vec2 StageView::toRig(ImVec2 screen) const
{
   const Vec2 canvas{(screen.x - origin.x) / zoom, (screen.y - origin.y) / zoom};
   return view.inverse().apply(canvas);
}

void RigStage::draw(Editor& editor, const StageView& stage, ImDrawList* draw)
{
   drawParts(editor, stage, draw);
   if ((_hoverPart >= 0) && (_hoverPart != editor.selectedPart()))
   {
      drawPartOutline(editor, stage, draw, _hoverPart, theme::color(theme::colors().hover, hoverOutlineAlpha), outlineWidth);
   }
   if (editor.selectedPart() >= 0)
   {
      drawPartOutline(editor, stage, draw, editor.selectedPart(), theme::color(theme::colors().accent), selectedOutlineWidth);
   }
   const bool isMeshTool = (editor.rigTool == RigTool::MeshPoints) || (editor.rigTool == RigTool::Weights);
   if (isMeshTool)
   {
      _meshTools.draw(editor, stage, draw);
   }
   drawBones(editor, stage, draw);
   if (!isMeshTool)
   {
      drawSelectedHandles(editor, stage, draw);
   }
   drawDragHint(editor, stage, draw);
}

const Texture* RigStage::textureOf(const std::string& imageName, const Image& image)
{
   UploadedImage& uploaded = _textures[imageName];
   if (uploaded.pixels != image.pixels.data())
   {
      uploaded.texture.upload(image);
      uploaded.pixels = image.pixels.data();
   }
   return &uploaded.texture;
}

void RigStage::drawParts(Editor& editor, const StageView& stage, ImDrawList* draw)
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const WorldPose world = solveWorld(rig, pose, editor.shownSkin());
   const int hiddenSlot = editor.project().markerSlot();
   const std::vector<std::vector<Vec2>> clips = screenClips(rig, pose, world, stage);
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      const RegionAttachment* attachment = shownAttachment(rig, pose, slot, editor.shownSkin());
      const std::string imageName = (attachment != nullptr) ? poseImageOf(rig, pose, slot, editor.shownSkin(), *attachment) : std::string();
      const Image* image = (attachment != nullptr) ? editor.project().image(imageName) : nullptr;
      if ((slot == hiddenSlot) || (image == nullptr) || image->isEmpty())
      {
         continue;
      }
      const ImTextureID texture = textureOf(imageName, *image)->id();
      const BlendMode blend = rig.slots[slot].blend;
      if (blend != BlendMode::Normal)
      {
         draw->AddCallback(blendPicturesAs, reinterpret_cast<void*>(static_cast<intptr_t>(blend)));
      }
      const std::vector<Vec2>& clip = clips[slot];
      if (!clip.empty())
      {
         // A masked part: only the pieces of its triangles inside the mask.
         if (attachment->mesh)
         {
            const Mesh& mesh = *attachment->mesh;
            const std::vector<TexturedTriangle> triangles =
               pictureTriangles(meshOnScreen(editor, stage, world, slot, *attachment), mesh.uvs, mesh.triangles);
            drawTriangles(draw, texture, clippedTriangles(clip, triangles));
         }
         else
         {
            const Affine imageToCanvas = attachmentToCanvas(*attachment, *image, world.bones[rig.slots[slot].bone], stage.view);
            const std::array<ImVec2, 4> c = imageCorners(stage, imageToCanvas, *image);
            const std::vector<TexturedTriangle> triangles =
               pictureTriangles({c.begin(), c.end()}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}}, {0, 1, 2, 0, 2, 3});
            drawTriangles(draw, texture, clippedTriangles(clip, triangles));
         }
      }
      else if (attachment->mesh)
      {
         drawMeshPicture(draw, texture, *attachment->mesh, meshOnScreen(editor, stage, world, slot, *attachment));
      }
      else
      {
         const Affine imageToCanvas = attachmentToCanvas(*attachment, *image, world.bones[rig.slots[slot].bone], stage.view);
         const std::array<ImVec2, 4> c = imageCorners(stage, imageToCanvas, *image);
         draw->AddImageQuad(texture, c[0], c[1], c[2], c[3], {0, 0}, {1, 0}, {1, 1}, {0, 1});
      }
      if (blend != BlendMode::Normal)
      {
         // Back to ImGui's own state, normal blending included, for the parts and outlines after.
         draw->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
      }
   }
}

void RigStage::drawPartOutline(Editor& editor, const StageView& stage, ImDrawList* draw, int slot, ImU32 color, float width)
{
   const Rig& rig = editor.rig();
   const RegionAttachment* attachment = shownAttachment(rig, editor.pose(), slot, editor.shownSkin());
   const Image* image =
      (attachment != nullptr) ? editor.project().image(poseImageOf(rig, editor.pose(), slot, editor.shownSkin(), *attachment)) : nullptr;
   if (image == nullptr)
   {
      return;
   }
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   if (attachment->mesh)
   {
      std::vector<ImVec2> outline = meshOnScreen(editor, stage, world, slot, *attachment);
      outline.resize(std::min<size_t>(outline.size(), attachment->mesh->hullLength));
      draw->AddPolyline(outline.data(), static_cast<int>(outline.size()), color, ImDrawFlags_Closed, theme::px(width));
      return;
   }
   const Affine imageToCanvas = attachmentToCanvas(*attachment, *image, world.bones[rig.slots[slot].bone], stage.view);
   const std::array<ImVec2, 4> corners = imageCorners(stage, imageToCanvas, *image);
   draw->AddPolyline(corners.data(), static_cast<int>(corners.size()), color, ImDrawFlags_Closed, theme::px(width));
}

// Bones as lines from joint to tip, the root as a cross, IK targets (hands, feet) as rings.
void RigStage::drawBones(Editor& editor, const StageView& stage, ImDrawList* draw)
{
   if (!editor.view.showBones)
   {
      return;
   }
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      const ImVec2 origin = stage.toScreen(world.origin(bone));
      const bool isSelected = bone == editor.selectedBone();
      const ImU32 color = isSelected ? theme::color(theme::colors().selection) : theme::color(theme::colors().bone, rigBoneShare);
      if (rig.isIkTarget(bone))
      {
         draw->AddCircle(origin, theme::px(targetRingRadius), theme::color(theme::colors().ikTarget), 0, theme::px(targetRingWidth));
         continue;
      }
      if (rig.bones[bone].parent < 0)
      {
         const float s = theme::px(rootCrossHalfSize);
         draw->AddLine({origin.x - s, origin.y}, {origin.x + s, origin.y}, color, theme::px(boneWidth));
         draw->AddLine({origin.x, origin.y - s}, {origin.x, origin.y + s}, color, theme::px(boneWidth));
         continue;
      }
      const ImVec2 tip = stage.toScreen(world.tip(bone, rig.bones[bone].length));
      draw->AddLine(origin, tip, color, theme::px(isSelected ? selectedBoneWidth : boneWidth));
      draw->AddCircleFilled(origin, theme::px(jointRadius), color);
   }
}

// The joint (pivot) of the selected bone as a ring with a cross, the end of its bone as a dot.
void RigStage::drawSelectedHandles(Editor& editor, const StageView& stage, ImDrawList* draw)
{
   const int bone = editor.selectedBone();
   const Rig& rig = editor.rig();
   if ((bone < 0) || rig.isIkTarget(bone))
   {
      return;
   }
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   const ImVec2 pivot = stage.toScreen(world.origin(bone));
   const ImU32 accent = theme::color(theme::colors().accentHovered);
   const HandleReach reach = reachOf(rig, world, stage, bone);
   if (rig.bones[bone].length > 0)
   {
      const ImVec2 tip = stage.toScreen(world.tip(bone, rig.bones[bone].length));
      const float tipSize = theme::px(std::min(tipRadius, reach.tip));
      draw->AddCircleFilled(tip, tipSize, theme::color(theme::colors().handleFill));
      draw->AddCircle(tip, tipSize, theme::color(theme::colors().selection), 0, theme::px(boneWidth));
   }
   const float jointSize = std::min(pivotRadius, reach.joint);
   const float cross = theme::px(jointSize + pivotCrossSize - pivotRadius);
   draw->AddLine({pivot.x - cross, pivot.y}, {pivot.x + cross, pivot.y}, accent, theme::px(1.5f));
   draw->AddLine({pivot.x, pivot.y - cross}, {pivot.x, pivot.y + cross}, accent, theme::px(1.5f));
   draw->AddCircleFilled(pivot, theme::px(jointSize), theme::color(theme::colors().handleFill));
   draw->AddCircle(pivot, theme::px(jointSize), accent, 0, theme::px(selectedBoneWidth));
}

void RigStage::drawDragHint(Editor& editor, const StageView& stage, ImDrawList* draw)
{
   const ImVec2 mouse = ImGui::GetMousePos();
   if (_drag.kind == DragKind::DrawBone)
   {
      const ImVec2 start = stage.toScreen(_drag.startMouse);
      draw->AddLine(start, mouse, theme::color(theme::colors().selection), theme::px(selectedBoneWidth));
      draw->AddCircleFilled(start, theme::px(jointRadius + 1), theme::color(theme::colors().selection));
      return;
   }
   if ((_drag.kind != DragKind::MovePart) || !_drag.hasMoved)
   {
      return;
   }
   const int target = attachTarget(editor, stage);
   if (target < 0)
   {
      return;
   }
   drawPartOutline(editor, stage, draw, target, theme::color(theme::colors().success), selectedOutlineWidth);
   drawHint(draw, mouse, "Release to hang it on " + editor.rig().slots[target].name, theme::colors().success);
}

int RigStage::partAt(Editor& editor, const StageView& stage, ImVec2 screen, int skippedBone) const
{
   const Rig& rig = editor.rig();
   const Pose& pose = editor.pose();
   const WorldPose world = solveWorld(rig, pose, editor.shownSkin());
   // The root's cross lies on top of the pictures, often on a foot, so it can always be picked.
   const int root = rootBone(rig);
   const bool isOnRoot =
      editor.view.showBones && (root >= 0) && (distance(screen, stage.toScreen(world.origin(root))) <= theme::px(boneHitDistance));
   if (isOnRoot && (skippedBone < 0))
   {
      return -1;
   }
   const Vec2 canvas{(screen.x - stage.origin.x) / stage.zoom, (screen.y - stage.origin.y) / stage.zoom};
   const int hiddenSlot = editor.project().markerSlot();
   for (int slot = static_cast<int>(rig.slots.size()) - 1; slot >= 0; --slot)
   {
      const RegionAttachment* attachment = shownAttachment(rig, pose, slot, editor.shownSkin());
      const Image* image =
         (attachment != nullptr) ? editor.project().image(poseImageOf(rig, pose, slot, editor.shownSkin(), *attachment)) : nullptr;
      const bool isSkipped = (skippedBone >= 0) && rig.isDescendant(rig.slots[slot].bone, skippedBone);
      if ((slot == hiddenSlot) || (image == nullptr) || image->isEmpty() || isSkipped)
      {
         continue;
      }
      if (attachment->mesh)
      {
         const Mesh& mesh = *attachment->mesh;
         const std::optional<Vec2> spot = meshPictureSpot(
            mesh, meshWorldPoints(mesh, world, poseDeformOf(rig, pose, slot, editor.shownSkin(), *attachment)), stage.toRig(screen)
         );
         const int x = spot ? std::clamp(static_cast<int>(spot->x * image->width), 0, image->width - 1) : 0;
         const int y = spot ? std::clamp(static_cast<int>(spot->y * image->height), 0, image->height - 1) : 0;
         if (spot && (image->at(x, y).a >= pickAlpha))
         {
            return slot;
         }
         continue;
      }
      const Affine imageToCanvas = attachmentToCanvas(*attachment, *image, world.bones[rig.slots[slot].bone], stage.view);
      const Vec2 pixel = imageToCanvas.inverse().apply(canvas);
      const int x = static_cast<int>(std::floor(pixel.x));
      const int y = static_cast<int>(std::floor(pixel.y));
      if ((x >= 0) && (y >= 0) && (x < image->width) && (y < image->height) && (image->at(x, y).a >= pickAlpha))
      {
         return slot;
      }
   }
   return -1;
}

int RigStage::boneAt(Editor& editor, const StageView& stage, ImVec2 screen) const
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   int best = -1;
   float bestDistance = theme::px(boneHitDistance);
   for (int bone = 0; bone < static_cast<int>(rig.bones.size()); ++bone)
   {
      if (rig.isIkTarget(bone))
      {
         continue;
      }
      const ImVec2 origin = stage.toScreen(world.origin(bone));
      const float d = distanceToSegment(screen, origin, stage.toScreen(world.tip(bone, rig.bones[bone].length)));
      if (d < bestDistance)
      {
         bestDistance = d;
         best = bone;
      }
   }
   return best;
}

int RigStage::attachTarget(Editor& editor, const StageView& stage) const
{
   const Rig& rig = editor.rig();
   const int bone = _drag.bone;
   const int parent = rig.bones[bone].parent;
   const bool isLoose = (parent >= 0) && (rig.bones[parent].parent < 0) && hasOwnPart(rig, bone);
   if (!isLoose)
   {
      return -1;
   }
   const Vec2 pivot = solveWorld(rig, editor.pose(), editor.shownSkin()).origin(bone);
   return partAt(editor, stage, stage.toScreen(pivot), bone);
}

bool RigStage::selectAt(Editor& editor, const StageView& stage, ImVec2 screen)
{
   const int part = partAt(editor, stage, screen);
   if (part >= 0)
   {
      editor.selectPart(part);
      return true;
   }
   const int bone = boneAt(editor, stage, screen);
   if (bone >= 0)
   {
      editor.selectBone(bone);
      return true;
   }
   return false;
}

void RigStage::handleMouse(Editor& editor, const StageView& stage, bool isCanvasHovered)
{
   if (_drag.kind == DragKind::None)
   {
      _hoverPart = isCanvasHovered ? partAt(editor, stage, ImGui::GetMousePos()) : -1;
      _hoverBone = ((_hoverPart < 0) && isCanvasHovered) ? boneAt(editor, stage, ImGui::GetMousePos()) : -1;
      if (_hoverPart >= 0)
      {
         ImGui::SetTooltip("%s", editor.rig().slots[_hoverPart].name.c_str());
      }
      else if (_hoverBone >= 0)
      {
         const BoneData& bone = editor.rig().bones[_hoverBone];
         ImGui::SetTooltip((bone.parent < 0) ? "%s: drag to move it, the character stays" : "%s", bone.name.c_str());
      }
   }
   const bool isMeshTool = (editor.rigTool == RigTool::MeshPoints) || (editor.rigTool == RigTool::Weights);
   if (isMeshTool && (_drag.kind == DragKind::None))
   {
      if (!_meshTools.handleMouse(editor, stage, isCanvasHovered) && isCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
      {
         // Off the picked mesh, a click picks the part there.
         const int part = partAt(editor, stage, ImGui::GetMousePos());
         if (part >= 0)
         {
            editor.selectPart(part);
         }
      }
      return;
   }
   if (isCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
   {
      startDrag(editor, stage);
   }
   if (_drag.kind == DragKind::None)
   {
      return;
   }
   if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
   {
      finishDrag(editor, stage);
      return;
   }
   const ImGuiIO& io = ImGui::GetIO();
   if ((io.MouseDelta.x != 0) || (io.MouseDelta.y != 0))
   {
      continueDrag(editor, stage.toRig(io.MousePos));
   }
}

// What a press starts: on the selected bone's end, turn it; on its joint, move the joint; on a
// part or a bone, pick it and move it. With the bone tool, a bone is drawn from there.
void RigStage::startDrag(Editor& editor, const StageView& stage)
{
   const Rig& rig = editor.rig();
   const WorldPose world = solveWorld(rig, editor.pose(), editor.shownSkin());
   const ImVec2 mouse = ImGui::GetMousePos();
   _drag = {};
   _drag.startMouse = stage.toRig(mouse);
   _drag.mouse = _drag.startMouse;
   const int part = partAt(editor, stage, mouse);
   const int bone = (part >= 0) ? rig.slots[part].bone : boneAt(editor, stage, mouse);
   const int selected = editor.selectedBone();
   if (editor.rigTool == RigTool::Bones)
   {
      // Drawing on from the end of the picked bone continues it, also where a picture lies over it.
      const bool continuesPicked =
         (selected >= 0) && (rig.bones[selected].length > 0) &&
         (distance(mouse, stage.toScreen(world.tip(selected, rig.bones[selected].length))) <= theme::px(handleHitRadius));
      _drag.kind = DragKind::DrawBone;
      _drag.bone = continuesPicked ? selected : std::max(bone, 0);
      return;
   }
   if ((selected >= 0) && !rig.isIkTarget(selected))
   {
      const HandleReach reach = reachOf(rig, world, stage, selected);
      const bool hasTip = rig.bones[selected].length > 0;
      if (hasTip && (distance(mouse, stage.toScreen(world.tip(selected, rig.bones[selected].length))) <= theme::px(reach.tip)))
      {
         _drag.kind = DragKind::TurnBone;
         _drag.bone = selected;
         return;
      }
      if (distance(mouse, stage.toScreen(world.origin(selected))) <= theme::px(reach.joint))
      {
         _drag.kind = DragKind::MovePivot;
         _drag.bone = selected;
         return;
      }
   }
   if (part >= 0)
   {
      editor.selectPart(part);
   }
   else
   {
      editor.selectBone(bone);
   }
   if ((bone >= 0) && !rig.isIkTarget(bone))
   {
      // The root moves alone: the character hangs on it, and moving both would change nothing to see.
      _drag.kind = (rig.bones[bone].parent < 0) ? DragKind::MovePivot : DragKind::MovePart;
      _drag.bone = bone;
      _drag.startOrigin = world.origin(bone);
   }
}

void RigStage::continueDrag(Editor& editor, Vec2 mouse)
{
   _drag.mouse = mouse;
   if (_drag.kind == DragKind::DrawBone)
   {
      return;
   }
   if (!_drag.hasMoved)
   {
      const char* labels[] = {"", "move part", "move joint", "turn bone", ""};
      editor.beginEdit(labels[static_cast<int>(_drag.kind)]);
      _drag.hasMoved = true;
   }
   Rig& rig = editor.project().spine.rig;
   editor.changeRig(
      [&]
      {
         const Rig before = rig;
         switch (_drag.kind)
         {
            case DragKind::MovePart:
               moveBone(rig, _drag.bone, _drag.startOrigin + (mouse - _drag.startMouse));
               break;
            case DragKind::MovePivot:
               movePivot(rig, _drag.bone, mouse);
               break;
            case DragKind::TurnBone:
               aimBone(rig, _drag.bone, mouse);
               break;
            case DragKind::None:
            case DragKind::DrawBone:
               break;
         }
         fitIkTargetsToChains(rig, before);
      }
   );
}

void RigStage::finishDrag(Editor& editor, const StageView& stage)
{
   if ((_drag.kind == DragKind::MovePart) && _drag.hasMoved)
   {
      attachLoosePart(editor, stage);
   }
   const bool isLongEnough =
      distance(ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left], ImGui::GetMousePos()) >= theme::px(minimumBonePixels);
   if ((_drag.kind == DragKind::DrawBone) && isLongEnough)
   {
      const Drag drawn = _drag;
      int added = -1;
      editor.editRig("draw bone", [&] { added = addBone(editor.project(), drawn.bone, drawn.startMouse, drawn.mouse); });
      editor.selectBone(added);
      editor.showStatus("Drew " + editor.rig().bones[added].name + ": draw on from its end, or press V to arrange");
   }
   _drag = {};
}

// A loose part (hanging from the root only) dropped with its joint on another part hangs on it.
// The first part hung on another points that part's bone at its joint, as a limb's bones do.
void RigStage::attachLoosePart(Editor& editor, const StageView& stage)
{
   const int target = attachTarget(editor, stage);
   if (target < 0)
   {
      return;
   }
   Rig& rig = editor.project().spine.rig;
   const std::string part = rig.bones[_drag.bone].name;
   const std::string holder = rig.slots[target].name;
   const int holderBone = rig.slots[target].bone;
   editor.changeRig([&] { hangOn(editor.project(), _drag.bone, holderBone); });
   editor.selectBone(rig.findBone(part));
   editor.showStatus(part + " hangs on " + holder + " now");
}

void RigStage::handleNudges(Editor& editor)
{
   const int bone = editor.selectedBone();
   const ImGuiIO& io = ImGui::GetIO();
   if ((bone < 0) || io.WantTextInput || io.KeyCtrl)
   {
      return;
   }
   const double step = io.KeyShift ? 1.0 : editor.project().settings.pixel.scale;
   Vec2 move;
   if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
   {
      move.x = -step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
   {
      move.x = step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
   {
      move.y = step;
   }
   if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
   {
      move.y = -step;
   }
   if ((move.x == 0) && (move.y == 0))
   {
      return;
   }
   Rig& rig = editor.project().spine.rig;
   const Vec2 origin = setupWorldWithoutIk(rig).origin(bone);
   editor.editRig(
      "nudge part",
      [&]
      {
         const Rig before = rig;
         if (rig.bones[bone].parent < 0)
         {
            movePivot(rig, bone, origin + move);  // the root moves alone, as when dragged
         }
         else
         {
            moveBone(rig, bone, origin + move);
         }
         fitIkTargetsToChains(rig, before);
      }
   );
}
