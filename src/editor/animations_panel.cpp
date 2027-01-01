#include "editor/animations_panel.h"

#include <cstdio>
#include <string>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float rowHeightFactor = 1.25f;
constexpr float listShare = 0.45f;
constexpr int minimumListRows = 3;
}  // namespace

void AnimationsPanel::startRename(int index)
{
   _renaming = index;
   _renameFocus = true;
}

void AnimationsPanel::draw(Editor& editor)
{
   ImGui::Begin(windowName);
   drawHeader(editor);
   drawList(editor);
   if (Animation* a = editor.animation())
   {
      drawSettings(editor, *a);
   }
   else if (ui::section("Setup pose"))
   {
      ui::hint("The setup pose is the rig itself: posing it here changes the rest pose of every animation.");
   }
   ImGui::End();
}

void AnimationsPanel::drawHeader(Editor& editor)
{
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textDim);
   ImGui::Text("%d animations", static_cast<int>(editor.project().spine.animations.size()));
   ImGui::PopStyleColor();
   ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight() * 4 - ImGui::GetStyle().ItemSpacing.x * 3);
   if (ui::iconButton(ICON_FA_FILE_VIDEO, "Motion from video: film a move, Kinetik keys it"))
   {
      editor.openMotionFromVideo();
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_VIDEO, "Live camera: the character copies you in front of the webcam"))
   {
      editor.openLiveCamera();
   }
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_PEOPLE_ARROWS, "Copy animations from another character"))
   {
      editor.openCopyAnimations();
   }
   guide_marks::item("animations:copy");
   ImGui::SameLine();
   if (ui::iconButton(ICON_FA_CIRCLE_PLUS, "New animation", "Ctrl+Shift+N"))
   {
      editor.openNewCyclePopup();
   }
   guide_marks::item("animations:new");
}

void AnimationsPanel::drawList(Editor& editor)
{
   const int count = static_cast<int>(editor.project().spine.animations.size());
   const float rowHeight = ImGui::GetFrameHeight() * rowHeightFactor;
   const float contentHeight = (count + 1) * rowHeight + ImGui::GetStyle().WindowPadding.y;
   const float available = ImGui::GetContentRegionAvail().y;
   const float height =
      std::clamp(contentHeight, minimumListRows * rowHeight, std::max(minimumListRows * rowHeight, available * listShare));

   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().appBackground);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(4), theme::px(4)});
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, theme::px(1)});
   ImGui::BeginChild("list", {0, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
   for (int i = -1; i < count; ++i)
   {
      drawRow(editor, i);
   }
   ImGui::EndChild();
   guide_marks::item("animations:list");
   ImGui::PopStyleVar(2);
   ImGui::PopStyleColor();
   drawContextMenu(editor);
   ImGui::Spacing();
}

void AnimationsPanel::drawRow(Editor& editor, int index)
{
   ImGui::PushID(index);
   if (_renaming == index)
   {
      drawRenameField(editor, index);
      ImGui::PopID();
      return;
   }
   const bool isSetup = index < 0;
   const Animation* a = isSetup ? nullptr : &editor.project().spine.animations[index];
   const std::string name = isSetup ? std::string("Setup pose") : a->name;
   const std::string label = std::string(isSetup ? ICON_FA_PERSON : ICON_FA_FILM) + "   " + name;
   const float rowHeight = ImGui::GetFrameHeight() * rowHeightFactor;
   const bool selected = editor.animationIndex() == index;

   ImGui::PushStyleColor(ImGuiCol_Text, isSetup ? theme::colors().textDim : theme::colors().text);
   if (ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick, {0, rowHeight}))
   {
      if (!selected)
      {
         editor.selectAnimation(index);
      }
      if (!isSetup && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
      {
         startRename(index);
      }
   }
   ImGui::PopStyleColor();
   // An animation opened from elsewhere (a command, an agent, Undo) scrolls into view once.
   if (selected && (index != _scrolledTo))
   {
      ui::scrollIntoView();
      _scrolledTo = index;
   }
   if (!isSetup && ImGui::IsItemClicked(ImGuiMouseButton_Right))
   {
      editor.selectAnimation(index);
      _contextMenuRequested = true;
   }
   if (isSetup)
   {
      ui::tooltip("The rig's rest pose, shared by all animations");
   }
   else
   {
      ui::tooltip("Double-click to rename, right-click for more");
   }

   // Frame count, right-aligned in the row.
   const std::string detail = isSetup ? std::string("rig") : std::to_string(a->frameCount) + " f";
   const ImVec2 rowMin = ImGui::GetItemRectMin();
   const ImVec2 rowMax = ImGui::GetItemRectMax();
   const ImVec2 size = ImGui::CalcTextSize(detail.c_str());
   ImGui::GetWindowDrawList()->AddText(
      {rowMax.x - size.x - theme::px(8), rowMin.y + (rowMax.y - rowMin.y - size.y) * 0.5f},
      theme::color(selected ? theme::colors().textDim : theme::colors().textFaint),
      detail.c_str()
   );
   ImGui::PopID();
}

void AnimationsPanel::drawRenameField(Editor& editor, int index)
{
   if (_renameFocus)
   {
      std::snprintf(_renameBuffer, sizeof(_renameBuffer), "%s", editor.project().spine.animations[index].name.c_str());
      ImGui::SetKeyboardFocusHere();
      _renameFocus = false;
   }
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::InputText("##rename", _renameBuffer, sizeof(_renameBuffer), ImGuiInputTextFlags_AutoSelectAll);
   if (ImGui::IsItemDeactivated())
   {
      // Enter or clicking elsewhere keeps the name, Escape drops it.
      if (!ImGui::IsKeyPressed(ImGuiKey_Escape))
      {
         editor.renameAnimation(index, _renameBuffer);
      }
      _renaming.reset();
   }
}

void AnimationsPanel::drawContextMenu(Editor& editor)
{
   if (_contextMenuRequested)
   {
      ImGui::OpenPopup("animation menu");
      _contextMenuRequested = false;
   }
   if (!ImGui::BeginPopup("animation menu"))
   {
      return;
   }
   auto item = [&editor](const char* icon, const char* label, const char* command)
   {
      const Command* c = editor.findCommand(command);
      const std::string text = std::string(icon) + "   " + label;
      if (ImGui::MenuItem(text.c_str(), c->shortcutLabel.c_str()))
      {
         c->run();
      }
   };
   item(ICON_FA_PEN, "Rename", "Rename animation");
   item(ICON_FA_CLONE, "Duplicate", "Duplicate animation");
   item(ICON_FA_RIGHT_LEFT, "Reverse", "Reverse animation");
   ImGui::Separator();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().danger);
   item(ICON_FA_TRASH, "Delete", "Delete animation");
   ImGui::PopStyleColor();
   ImGui::EndPopup();
}

void AnimationsPanel::drawSettings(Editor& editor, Animation& a)
{
   if (!ui::section("Animation settings") || !ui::beginProperties("settings", 92))
   {
      return;
   }
   ui::property("Name");
   char name[128];
   std::snprintf(name, sizeof(name), "%s", a.name.c_str());
   if (ImGui::InputText("##name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue))
   {
      editor.renameAnimation(editor.animationIndex(), name);
   }

   ui::property("Frames", "The number of frames in the cycle (the loop end is not counted).");
   int frames = a.frameCount;
   if (ImGui::InputInt("##frames", &frames) && (frames >= 1))
   {
      editor.edit("frame count", [&] { a.frameCount = frames; });
   }

   ui::property("Frame rate");
   float fps = static_cast<float>(framesPerSecond(a.frameMilliseconds));
   if (ImGui::DragFloat("##fps", &fps, 0.1f, 1.0f, static_cast<float>(maxFramesPerSecond), "%.1f fps"))
   {
      editor.edit("frame rate", [&] { a.frameMilliseconds = frameMillisecondsAt(std::max(1.0f, fps)); });
   }
   ui::tooltip("Drag or double-click to type. Each frame is shown for 1000 / fps milliseconds.");
   ui::property("");
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
   ImGui::Text("%.0f ms per frame", a.frameMilliseconds);
   ImGui::PopStyleColor();

   ui::property("Playback");
   int loop = static_cast<int>(a.loopMode);
   if (ImGui::Combo("##loop", &loop, "Loop\0Ping-pong\0Once\0"))
   {
      editor.edit("playback mode", [&] { a.loopMode = static_cast<LoopMode>(loop); });
   }

   ui::property("Drawn facing", "The direction the animation is drawn in; the other direction is exported mirrored.");
   int facing = a.facesRight ? 0 : 1;
   if (ImGui::Combo("##facing", &facing, "Right\0Left\0"))
   {
      editor.edit("facing", [&] { a.facesRight = (facing == 0); });
   }
   drawCellSettings(editor, a);
   ui::endProperties();
}

void AnimationsPanel::drawCellSettings(Editor& editor, Animation& a)
{
   ui::property("Sprite cell", "Each animation can have its own cell size, e.g. a wider one for a wall slide.");
   bool ownCell = a.cell.has_value();
   if (ImGui::Checkbox("Own size", &ownCell))
   {
      editor.edit("cell", [&] { a.cell = ownCell ? std::optional<CellLayout>(editor.project().settings.pixel.cell) : std::nullopt; });
   }
   if (!a.cell)
   {
      return;
   }
   ui::property("Size", "Width and height of the cell in sprite pixels.");
   int size[2] = {a.cell->width, a.cell->height};
   if (ImGui::InputInt2("##size", size) && (size[0] > 0) && (size[1] > 0))
   {
      editor.edit(
         "cell",
         [&]
         {
            a.cell->width = size[0];
            a.cell->height = size[1];
         }
      );
   }
   ui::property("Origin", "Where the rig's root lands in the cell, in sprite pixels.");
   float origin[2] = {static_cast<float>(a.cell->origin.x), static_cast<float>(a.cell->origin.y)};
   if (ImGui::InputFloat2("##origin", origin, "%.0f"))
   {
      editor.edit("cell origin", [&] { a.cell->origin = {origin[0], origin[1]}; });
   }
}
