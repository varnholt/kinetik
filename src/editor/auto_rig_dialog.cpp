#include "editor/auto_rig_dialog.h"

#include <algorithm>

#include <imgui.h>

#include "editor/editor.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "io/file_kinds.h"
#include "io/layered_file.h"
#include "motion/pose_detector.h"

namespace
{
constexpr float dialogWidth = 560;
constexpr float dialogHeight = 640;
constexpr float viewportShare = 0.9f;
constexpr float messageWidth = 440;  // the dialog when it only says why there is nothing to rig
constexpr float buttonWidth = 110;
constexpr float pivotRadius = 4;
constexpr float boneThickness = 2;
constexpr uint8_t tintStrength = 90;  // of 255: how strongly each part shows its colour

// A colour per part, so the artist sees where the picture is cut.
Rgba partTint(size_t index)
{
   static constexpr Rgba tints[] = {
      {230, 90, 90, 255}, {90, 180, 230, 255}, {120, 210, 110, 255}, {240, 190, 70, 255}, {180, 120, 230, 255}, {80, 210, 200, 255}
   };
   return tints[index % std::size(tints)];
}

void tint(Rgba& pixel, Rgba colour)
{
   auto mix = [](uint8_t from, uint8_t to) { return static_cast<uint8_t>(((from * (255 - tintStrength)) + (to * tintStrength)) / 255); };
   pixel = {mix(pixel.r, colour.r), mix(pixel.g, colour.g), mix(pixel.b, colour.b), pixel.a};
}

Image composed(const LayeredImage& drawing, bool isTinted)
{
   Image canvas(drawing.width, drawing.height);
   canvas.clear({});
   for (size_t i = 0; i < drawing.layers.size(); ++i)
   {
      Image layer = drawing.layers[i].image;
      if (isTinted)
      {
         for (Rgba& pixel : layer.pixels)
         {
            tint(pixel, partTint(i));
         }
      }
      blendOver(layer, canvas, drawing.layers[i].left, drawing.layers[i].top);
   }
   return canvas;
}

// The drawing the parts were imported from, as far as the parts reach.
LayeredImage drawingOf(std::vector<DrawnLayer> layers)
{
   LayeredImage drawing;
   for (const DrawnLayer& layer : layers)
   {
      drawing.width = std::max(drawing.width, layer.left + layer.image.width);
      drawing.height = std::max(drawing.height, layer.top + layer.image.height);
   }
   drawing.layers = std::move(layers);
   return drawing;
}

const char* describe(RigSource source)
{
   switch (source)
   {
      case RigSource::PoseModel:
         return "Bones at the joints of the person in the picture";
      case RigSource::LayerNames:
         return "Bones from the layers' names and places";
      case RigSource::Outline:
         return "Bones at the legs, arms and head of the figure's outline";
      case RigSource::Shape:
         return "Bones along the middle of the picture's shape";
   }
   return "";
}

std::string nameOf(const std::filesystem::path& file)
{
   const std::u8string stem = file.stem().u8string();
   return {stem.begin(), stem.end()};
}
}  // namespace

void AutoRigDialog::reset()
{
   _openRequested = true;
   _isAskingForPath = false;
   _problem.clear();
   _base = {};
   _picture = {};
   _wholeName.clear();
   _cut = {};
   _pieces = Pieces::Cut;
   _preview = {};
   _previewOrigin = {};
}

void AutoRigDialog::askForPicture()
{
   reset();
   _isAskingForPath = true;
}

void AutoRigDialog::openPicture(const std::filesystem::path& picture)
{
   reset();
   _base.source = picture;
   if (hasFileKind(picture, layeredFileKinds()))
   {
      auto drawing = loadLayeredFile(picture);
      if (!drawing)
      {
         _problem = drawing.error();
         return;
      }
      // Auto-rig works from the drawing's first frame; frame images come in with Import layers.
      std::erase_if(drawing->layers, [](const DrawnLayer& layer) { return !layer.frameOf.empty(); });
      _base.isLayeredFile = true;
      _base.proposal = proposeFromLayers(drawing->layers);
      _base.drawing = std::move(*drawing);
      updatePreview();
      return;
   }
   auto image = loadPng(picture);
   if (!image)
   {
      _problem = "Auto-rig reads PNG pictures and Photoshop or Aseprite files";
      return;
   }
   _picture = std::move(*image);
   _wholeName = nameOf(picture);
   suggestForPicture();
}

void AutoRigDialog::openProjectParts(Editor& editor)
{
   reset();
   const Project& project = editor.project();
   if (std::vector<DrawnLayer> layers = partsOnCanvas(project); !layers.empty())
   {
      _base.proposal = proposeFromLayers(layers);
      _preview = composed(drawingOf(std::move(layers)), false);
      cropToDrawing();
      _texture.upload(_preview);
      return;
   }
   const Rig& rig = project.spine.rig;
   const bool isOnePicture = (rig.slots.size() == 1) && (rig.slots[0].attachments.size() == 1);
   const std::string name = isOnePicture ? rig.slots[0].attachments[0].imageName() : std::string();
   const Image* image = isOnePicture ? project.image(name) : nullptr;
   if (image == nullptr)
   {
      // Part images added one by one carry no drawing that shows where each part belongs.
      _problem = (rig.slots.size() > 1)
                    ? "Auto-rig cannot place part images added one by one: nothing shows where each belongs. Rig them by hand: drag "
                      "each part's dot to its joint and drop the part onto the one it hangs from. Auto-rig works on one picture of "
                      "the whole character, or on the layers of a Photoshop or Aseprite file."
                    : "Auto-rig needs one picture of the character, or the parts of a Photoshop or Aseprite file. "
                      "Open one from the start screen, or drop a single picture into an empty character.";
      return;
   }
   _picture = *image;
   _wholeName = name;
   _base.replacedPart = 0;
   suggestForPicture();
}

void AutoRigDialog::suggestForPicture()
{
   auto detector = createPoseDetector();
   _base.proposal = proposeForPicture(_picture, detector ? detector->get() : nullptr, detector ? std::string() : detector.error());
   _cut = cutIntoParts(_picture, _base.proposal);
   updatePreview();
}

void AutoRigDialog::updatePreview()
{
   if (_picture.isEmpty())
   {
      _preview = composed(_base.drawing, false);
   }
   else
   {
      _preview = (_pieces == Pieces::Cut) ? composed(_cut, true) : _picture;
   }
   cropToDrawing();
   _texture.upload(_preview);
}

// The preview shows the character, not the empty canvas around it.
void AutoRigDialog::cropToDrawing()
{
   int left = _preview.width;
   int top = _preview.height;
   int right = -1;
   int bottom = -1;
   for (int y = 0; y < _preview.height; ++y)
   {
      for (int x = 0; x < _preview.width; ++x)
      {
         if (_preview.at(x, y).a > 0)
         {
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x);
            bottom = std::max(bottom, y);
         }
      }
   }
   _previewOrigin = {};
   if (right < left)
   {
      return;
   }
   const int margin = std::max(right - left, bottom - top) / 20;
   left = std::max(0, left - margin);
   top = std::max(0, top - margin);
   right = std::min(_preview.width - 1, right + margin);
   bottom = std::min(_preview.height - 1, bottom + margin);
   _preview = cropped(_preview, left, top, right - left + 1, bottom - top + 1);
   _previewOrigin = {static_cast<double>(left), static_cast<double>(top)};
}

AutoRigPlan AutoRigDialog::plan() const
{
   AutoRigPlan result = _base;
   if (_picture.isEmpty())
   {
      return result;
   }
   if (_pieces != Pieces::Cut)
   {
      result.bends = (_pieces == Pieces::Bend);
      result.proposal = withWholePicture(result.proposal, _wholeName, _picture);
      result.drawing = {_picture.width, _picture.height, false, {{_wholeName, _picture, 0, 0}}};
   }
   else
   {
      result.drawing = _cut;
   }
   return result;
}

void AutoRigDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
   }
   // A message is only as large as its text; the preview gets a large window, sized afresh when
   // a loaded picture replaces the message.
   const bool showsPreview = _problem.empty() && !_isAskingForPath;
   const ImGuiCond sizing = (showsPreview == _showedPreview) ? ImGuiCond_Appearing : ImGuiCond_Always;
   _showedPreview = showsPreview;
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), sizing, {0.5f, 0.5f});
   if (showsPreview)
   {
      ImGui::SetNextWindowSize(
         {std::min(theme::px(dialogWidth), viewport->WorkSize.x * viewportShare),
          std::min(theme::px(dialogHeight), viewport->WorkSize.y * viewportShare)},
         sizing
      );
   }
   else
   {
      ImGui::SetNextWindowSize({std::min(theme::px(messageWidth), viewport->WorkSize.x * viewportShare), 0});
   }
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | (showsPreview ? 0 : ImGuiWindowFlags_NoResize);
   if (!ImGui::BeginPopupModal(windowName, nullptr, flags))
   {
      return;
   }
   if (_isAskingForPath)
   {
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
      ImGui::InputTextWithHint("##path", "path to a .png, .psd or .aseprite picture of the character", _path, sizeof(_path));
      if (ImGui::Button("Load"))
      {
         openPicture(_path);
      }
   }
   else if (!_problem.empty())
   {
      ui::hint(_problem.c_str());
   }
   else
   {
      ImGui::TextUnformatted(describe(_base.proposal.source));
      if (!_base.proposal.note.empty())
      {
         ui::hint(_base.proposal.note.c_str());
      }
      if (!_picture.isEmpty())
      {
         const std::pair<Pieces, const char*> choices[] = {
            {Pieces::Cut, "Cut into parts"}, {Pieces::Bend, "One picture that bends"}, {Pieces::Whole, "Keep the picture stiff"}
         };
         for (const auto& [pieces, label] : choices)
         {
            if (pieces != Pieces::Cut)
            {
               ImGui::SameLine();
            }
            if (ImGui::RadioButton(label, _pieces == pieces))
            {
               _pieces = pieces;
               updatePreview();
            }
         }
      }
      const float buttonsHeight = (ImGui::GetFrameHeightWithSpacing() * 2) + (ImGui::GetStyle().ItemSpacing.y * 3);
      drawPreview(ImGui::GetContentRegionAvail().y - buttonsHeight);
      ui::hint("Fix anything in Rig mode afterwards: drag pivots, draw bones, rename parts.");
   }
   drawButtons(editor);
   ImGui::EndPopup();
}

void AutoRigDialog::drawPreview(float height)
{
   const ImVec2 available{ImGui::GetContentRegionAvail().x, std::max(height, theme::px(80))};
   if (_preview.isEmpty())
   {
      ImGui::Dummy(available);
      return;
   }
   const float scale = std::min(available.x / _preview.width, available.y / _preview.height);
   const ImVec2 cursor = ImGui::GetCursorScreenPos();
   const ImVec2 corner{cursor.x + ((available.x - (_preview.width * scale)) / 2), cursor.y};
   auto toScreen = [&](Vec2 p)
   {
      const Vec2 shown = p - _previewOrigin;
      return ImVec2{corner.x + (static_cast<float>(shown.x) * scale), corner.y + (static_cast<float>(shown.y) * scale)};
   };
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddImage(_texture.id(), corner, {corner.x + (_preview.width * scale), corner.y + (_preview.height * scale)});
   draw->PushClipRect(cursor, {cursor.x + available.x, cursor.y + available.y}, true);
   for (const ProposedBone& bone : _base.proposal.bones)
   {
      const ImU32 colour = theme::color(bone.isLimbEnd ? theme::colors().key : theme::colors().accent);
      draw->AddLine(toScreen(bone.start), toScreen(bone.end), colour, theme::px(boneThickness));
      draw->AddCircleFilled(toScreen(bone.start), theme::px(pivotRadius), colour);
   }
   draw->PopClipRect();
   ImGui::Dummy(available);
}

// Cancel and Auto-rig at the bottom right, as in the other dialogs; Auto-rig only when there is
// something to rig.
void AutoRigDialog::drawButtons(Editor& editor)
{
   const bool canRig = _problem.empty() && !_isAskingForPath;
   const float width = theme::px(buttonWidth);
   const float buttonsWidth = canRig ? ((width * 2) + ImGui::GetStyle().ItemSpacing.x) : width;
   ImGui::Spacing();
   ImGui::Separator();
   ImGui::Spacing();
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonsWidth);
   if (ImGui::Button("Cancel", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   if (!canRig)
   {
      return;
   }
   ImGui::SameLine();
   if (ui::primaryButton("Auto-rig", {width, 0}))
   {
      editor.applyAutoRig(plan());
      ImGui::CloseCurrentPopup();
   }
}
