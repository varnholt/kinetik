#include "editor/export_dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <IconsFontAwesome6.h>

#include "editor/editor.h"
#include "editor/file_dialog.h"
#include "editor/guide_marks.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "exporters/export_all.h"
#include "exporters/exporter_registry.h"
#include "exporters/spine_runtime_exporter.h"
#include "exporters/video_export.h"

namespace
{
constexpr float dialogWidth = 600.0f;
constexpr float labelWidth = 130.0f;
constexpr float buttonWidth = 110.0f;
constexpr std::string_view gifExporterId = "gif";
constexpr std::string_view videoExporterId = "video";
constexpr std::string_view spineExporterId = "spine";
constexpr float extrasColumn = 0.55f;  // where a format's own setting starts on its row
constexpr int maxGifScale = 8;
constexpr float smallestPercent = 10.0f;
constexpr float largestPercent = 400.0f;
constexpr float percent = 100.0f;
constexpr int largestPadding = 8;
constexpr float longestVideoSeconds = 60.0f;
constexpr std::array<int, 4> pageSizes{512, 1024, 2048, 4096};
constexpr int animationColumns = 3;
constexpr float animationListRows = 6.5f;  // rows shown before the list scrolls

// A one-click choice of formats for a common goal.
struct ExportPreset
{
   ui::Segment segment;
   std::vector<std::string_view> exporterIds;
};

const std::vector<ExportPreset>& exportPresets()
{
   static const std::vector<ExportPreset> presets{
      {{ICON_FA_TABLE_CELLS "  Pixel art sheet", "Sprite sheet with the engine's and Aseprite's JSON, and a GIF of each animation"},
       {"engine", "aseprite", "gif"}},
      {{ICON_FA_GAMEPAD "  Game runtime", "Spine JSON and a packed texture atlas: any Spine runtime loads them as they are"},
       {spineExporterId}},
      {{ICON_FA_FILM "  Video", "A smooth video of each animation"}, {videoExporterId}},
      {{ICON_FA_IMAGES "  PNG frames", "Smooth, full-size PNG frames of each animation, for video editors and engines"}, {"sequence"}},
      {{ICON_FA_GLOBE "  Web page", "One HTML file that plays the character in any browser, to share or to put on a web site"}, {"web"}},
   };
   return presets;
}

// The preset whose formats are exactly the chosen ones, or -1.
int matchingPreset(const ExportSettings& e)
{
   const auto& presets = exportPresets();
   for (size_t i = 0; i < presets.size(); ++i)
   {
      const bool isMatch = std::ranges::all_of(
         exporters(),
         [&](const auto& exporter)
         { return exporter->isChosen(e) == (std::ranges::find(presets[i].exporterIds, exporter->id()) != presets[i].exporterIds.end()); }
      );
      if (isMatch)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

}  // namespace

void ExportDialog::setLastReport(const ExportReport& report)
{
   _written = static_cast<int>(report.written.size());
   _lastError = report.errors.empty() ? std::string() : report.errors.front();
   _lastNote = report.notes.empty() ? std::string() : report.notes.front();
}

void ExportDialog::draw(Editor& editor)
{
   if (_openRequested)
   {
      ImGui::OpenPopup(windowName);
      _openRequested = false;
      _written = -1;
      _lastError.clear();
      _lastNote.clear();
      _hasFfmpeg.reset();
   }
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({theme::px(dialogWidth), 0});
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::px(18), theme::px(14)});
   const bool open = ImGui::BeginPopupModal(windowName, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
   ImGui::PopStyleVar();
   if (!open)
   {
      return;
   }
   ui::hint("Writes the ticked animations with the settings below. The settings are saved with the project.");
   ImGui::Spacing();
   editor.beginSettingsWidgets();
   const float footerHeight = (_footerHeight > 0) ? _footerHeight : (ImGui::GetFrameHeightWithSpacing() * 2);
   ui::beginDialogBody("settings", footerHeight);
   drawDestination(editor);
   drawAnimationChoice(editor);
   drawFiles(editor);
   ui::endDialogBody();
   const float footerTop = ImGui::GetCursorPosY();
   drawResult(editor);
   ImGui::Spacing();
   ImGui::Separator();
   ImGui::Spacing();
   drawButtons(editor);
   _footerHeight = ImGui::GetCursorPosY() - footerTop;
   editor.endSettingsWidgets("export settings");
   ui::keepDialogInWindow();
   ImGui::EndPopup();
}

void ExportDialog::drawDestination(Editor& editor)
{
   ExportSettings& e = editor.project().settings.exports;
   if (!ui::section("Destination") || !ui::beginProperties("destination", labelWidth))
   {
      return;
   }
   ui::property("Folder", "Relative to the project file");
   ui::inputText("##folder", e.folder);
   ui::property("Sheet name", "File name of the sprite sheet, without .png");
   ui::inputText("##sheet", e.sheetName);
   ui::property("Name prefix", "Animation names in the engine file are <prefix><animation>_r / _l, e.g. player_walk_r.");
   ui::inputText("##prefix", e.namePrefix);
   ui::property("Engine texture", "The texture path written into the engine's animation JSON. Empty: the sheet image's name.");
   ui::inputText("##texture", e.engineTexture);
   ui::property("");
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
   const std::string resolved = editor.project().resolve(e.folder).string();
   ImGui::TextWrapped("%s", resolved.c_str());
   ImGui::PopStyleColor();
   ui::endProperties();
   ImGui::Spacing();
}

// A checkbox per animation, all ticked at first, so one changed animation can be exported alone.
void ExportDialog::drawAnimationChoice(Editor& editor)
{
   const std::vector<Animation>& animations = editor.project().spine.animations;
   const size_t chosen = chosenAnimations(editor).size();
   const std::string title = "Animations (" + std::to_string(chosen) + " of " + std::to_string(animations.size()) + ")###animations";
   if (!ui::section(title.c_str()))
   {
      return;
   }
   if (ImGui::SmallButton("All"))
   {
      _leftOut.clear();
   }
   ui::tooltip("Tick every animation");
   ImGui::SameLine();
   if (ImGui::SmallButton("None"))
   {
      for (const Animation& animation : animations)
      {
         _leftOut.insert(animation.name);
      }
   }
   ui::tooltip("Untick every animation, then tick the ones to export");
   const float rowHeight = ImGui::GetFrameHeightWithSpacing();
   const float listHeight =
      std::min(rowHeight * animationListRows, rowHeight * std::ceil(static_cast<float>(animations.size()) / animationColumns));
   if (ImGui::BeginTable("animations", animationColumns, ImGuiTableFlags_ScrollY, {0, listHeight}))
   {
      for (const Animation& animation : animations)
      {
         ImGui::TableNextColumn();
         bool isChosen = !_leftOut.contains(animation.name);
         if (ImGui::Checkbox(animation.name.c_str(), &isChosen))
         {
            if (isChosen)
            {
               _leftOut.erase(animation.name);
            }
            else
            {
               _leftOut.insert(animation.name);
            }
         }
      }
      ImGui::EndTable();
   }
   ImGui::Spacing();
}

std::set<std::string> ExportDialog::chosenAnimations(Editor& editor) const
{
   std::set<std::string> chosen;
   for (const Animation& animation : editor.project().spine.animations)
   {
      if (!_leftOut.contains(animation.name))
      {
         chosen.insert(animation.name);
      }
   }
   return chosen;
}

void ExportDialog::drawFiles(Editor& editor)
{
   ExportSettings& e = editor.project().settings.exports;
   if (!ui::section("Files"))
   {
      return;
   }
   drawPresets(e);
   ImGui::Spacing();
   drawFormats(e, false);
   ImGui::Spacing();
   drawFormats(e, true);
   ImGui::Spacing();
   ui::heading("Options");
   drawSkinChoice(editor);
   ImGui::Spacing();
}

// One click picks the formats for a goal; the checkboxes below fine-tune them.
void ExportDialog::drawPresets(ExportSettings& e)
{
   const auto& presets = exportPresets();
   std::vector<ui::Segment> segments;
   for (const ExportPreset& preset : presets)
   {
      segments.push_back(preset.segment);
   }
   int selected = matchingPreset(e);
   ImGui::BeginGroup();
   const bool isPicked = ui::segmented("presets", &selected, segments);
   ImGui::EndGroup();
   guide_marks::item("export:presets");
   if (isPicked)
   {
      for (const auto& exporter : exporters())
      {
         const auto& ids = presets[selected].exporterIds;
         exporter->setChosen(e, std::ranges::find(ids, exporter->id()) != ids.end());
      }
   }
}

void ExportDialog::drawFormats(ExportSettings& e, bool isSmooth)
{
   const OutputStyle style = isSmooth ? OutputStyle::Smooth : OutputStyle::PixelArt;
   ui::heading(isSmooth ? "Smooth art" : "Pixel art");
   for (const auto& exporter : exporters())
   {
      if (exporter->style() != style)
      {
         continue;
      }
      const std::string label(exporter->label());
      bool isChosen = exporter->isChosen(e);
      if (ImGui::Checkbox(label.c_str(), &isChosen))
      {
         exporter->setChosen(e, isChosen);
      }
      drawFormatExtras(e, *exporter);
   }
   if (isSmooth)
   {
      drawSmoothSize(e);
      drawVideoLength(e);
   }
   else
   {
      drawPixelArtOptions(e);
   }
}

// Options of the pixel art formats only: the smooth formats always write each frame as it is drawn.
void ExportDialog::drawPixelArtOptions(ExportSettings& e)
{
   const bool isPixelArtChosen = std::ranges::any_of(
      exporters(), [&](const auto& exporter) { return (exporter->style() == OutputStyle::PixelArt) && exporter->isChosen(e); }
   );
   ImGui::BeginDisabled(!isPixelArtChosen);
   ImGui::Checkbox("Both directions in sprite sheets (_r, and mirrored _l)", &e.bothDirections);
   ui::tooltip("The sprite sheet and Aseprite sheet get a mirrored, left-facing copy of each animation. Smooth formats face one way.");
   ImGui::Checkbox("Merge repeated pixel art frames into longer ones", &e.mergeIdenticalFrames);
   ui::tooltip("Pixel art frames that look the same are written once, with a longer duration. Smooth formats keep every frame.");
   ImGui::EndDisabled();
}

// The one setting a format has, on its row or right below it.
void ExportDialog::drawFormatExtras(ExportSettings& e, const Exporter& exporter)
{
   if (exporter.id() == gifExporterId)
   {
      drawGifScale(e);
   }
   else if (exporter.id() == videoExporterId)
   {
      drawVideoFormat(e);
   }
   else if (exporter.id() == spineExporterId)
   {
      drawAtlasOptions(e);
   }
}

// Next to the GIF checkbox: how much bigger than the sprites the GIFs are.
void ExportDialog::drawGifScale(ExportSettings& e)
{
   ImGui::SameLine(ImGui::GetContentRegionAvail().x * extrasColumn);
   ImGui::BeginDisabled(!e.gifs);
   ImGui::AlignTextToFramePadding();
   ImGui::TextDisabled("Scale");
   ImGui::SameLine();
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::SliderInt("##gifscale", &e.gifScale, 1, maxGifScale, "%dx");
   ImGui::EndDisabled();
}

// Next to the video checkbox: the file type, and a word when FFmpeg is needed but missing.
void ExportDialog::drawVideoFormat(ExportSettings& e)
{
   ImGui::SameLine(ImGui::GetContentRegionAvail().x * extrasColumn);
   ImGui::BeginDisabled(!e.videos);
   ImGui::AlignTextToFramePadding();
   ImGui::TextDisabled("Format");
   ImGui::SameLine();
   ImGui::SetNextItemWidth(-FLT_MIN);
   const VideoFormatInfo& current = videoFormatNamed(e.videoFormat);
   const std::string currentLabel(current.label);
   if (ImGui::BeginCombo("##videoformat", currentLabel.c_str()))
   {
      for (const VideoFormatInfo& format : videoFormats())
      {
         const std::string label(format.label);
         if (ImGui::Selectable(label.c_str(), format.name == current.name))
         {
            e.videoFormat = std::string(format.name);
         }
      }
      ImGui::EndCombo();
   }
   ImGui::EndDisabled();
   if (!e.videos || !current.needsFfmpeg)
   {
      return;
   }
   if (!_hasFfmpeg)
   {
      _hasFfmpeg = isFfmpegInstalled();
   }
   if (!*_hasFfmpeg)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().warning);
      ImGui::TextWrapped("FFmpeg is not installed: the videos become animated PNGs. Install FFmpeg (free, ffmpeg.org) for MP4 and WebM.");
      ImGui::PopStyleColor();
   }
}

// Below the atlas checkbox: the game's Spine version, and folded away, how the parts are packed.
void ExportDialog::drawAtlasOptions(ExportSettings& e)
{
   if (!e.spineRuntime)
   {
      return;
   }
   ImGui::Indent();
   if (ui::beginProperties("spineversion", labelWidth))
   {
      ui::property("Spine version", "The version of the Spine runtime in your game; it loads no other. Physics needs 4.2 or newer");
      if (ImGui::BeginCombo("##spineversion", e.spineVersion.c_str()))
      {
         for (const std::string& version : runtimeSpineVersions())
         {
            if (ImGui::Selectable(version.c_str(), version == e.spineVersion))
            {
               e.spineVersion = version;
            }
         }
         ImGui::EndCombo();
      }
      ui::endProperties();
   }
   if (ImGui::TreeNodeEx("Atlas options", ImGuiTreeNodeFlags_SpanAvailWidth))
   {
      AtlasSettings& atlas = e.atlas;
      if (ui::beginProperties("atlas", labelWidth))
      {
         ui::property("Page size", "The longest side of a texture page; more parts go onto more pages");
         const std::string size = std::to_string(atlas.maxPageSize);
         if (ImGui::BeginCombo("##pagesize", size.c_str()))
         {
            for (const int side : pageSizes)
            {
               if (ImGui::Selectable(std::to_string(side).c_str(), side == atlas.maxPageSize))
               {
                  atlas.maxPageSize = side;
               }
            }
            ImGui::EndCombo();
         }
         ui::property("Padding", "Transparent pixels between the parts, so they never bleed into each other");
         ImGui::SliderInt("##padding", &atlas.padding, 0, largestPadding, "%d px");
         ui::endProperties();
      }
      ImGui::Checkbox("Trim transparent borders", &atlas.trim);
      ImGui::Checkbox("Rotate parts to pack tighter", &atlas.rotate);
      ImGui::Checkbox("Power of two page sizes", &atlas.powerOfTwo);
      ui::tooltip("Only old graphics hardware needs page sides like 512 or 1024");
      ImGui::TreePop();
   }
   ImGui::Unindent();
}

// How big the smooth frames and videos are, compared with the art.
void ExportDialog::drawSmoothSize(ExportSettings& e)
{
   if (!e.pngSequences && !e.videos)
   {
      return;
   }
   if (!ui::beginProperties("smooth", labelWidth))
   {
      return;
   }
   ui::property("Size", "100% draws the parts at their own resolution");
   float size = static_cast<float>(e.smoothScale) * percent;
   if (ImGui::SliderFloat("##smoothsize", &size, smallestPercent, largestPercent, "%.0f%%"))
   {
      e.smoothScale = size / percent;
   }
   ui::endProperties();
}

// How long each video lasts: one playthrough, or the animation looped for some seconds.
void ExportDialog::drawVideoLength(ExportSettings& e)
{
   if (!e.videos)
   {
      return;
   }
   if (!ui::beginProperties("videolength", labelWidth))
   {
      return;
   }
   ui::property(
      "Video length",
      "Loops each animation for this many seconds, so a short walk cycle becomes a longer clip. At the far left: each animation "
      "plays once. An animation set to play once holds its last frame."
   );
   float seconds = static_cast<float>(e.videoSeconds);
   const char* shown = (seconds > 0) ? "Loop for %.1f s" : "Play once";
   if (ImGui::SliderFloat("##videoseconds", &seconds, 0.0f, longestVideoSeconds, shown))
   {
      e.videoSeconds = std::max(0.0, static_cast<double>(seconds));
   }
   ui::endProperties();
}

void ExportDialog::drawSkinChoice(Editor& editor)
{
   const Rig& rig = editor.rig();
   if (rig.skins.empty())
   {
      return;
   }
   ExportSettings& e = editor.project().settings.exports;
   ImGui::Checkbox("Every skin, each in a folder of its name", &e.everySkin);
   ui::tooltip(
      "The default skin goes into the export folder, every other skin into a folder of its name inside it, with the same file names."
   );
   if (!e.everySkin)
   {
      const Project& project = editor.project();
      const int skin = editor.shownSkin();
      const std::filesystem::path folder = std::filesystem::relative(skinExportFolder(project, skin), project.projectFile().parent_path());
      const std::string shown = "Exports only the skin shown, " + rig.skinName(skin) + ", into " + folder.generic_string();
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().textFaint);
      ImGui::TextWrapped("%s", shown.c_str());
      ImGui::PopStyleColor();
   }
}

void ExportDialog::drawResult(Editor& editor)
{
   if (!_lastError.empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().danger);
      ImGui::TextWrapped(ICON_FA_TRIANGLE_EXCLAMATION "  %s", _lastError.c_str());
      ImGui::PopStyleColor();
      return;
   }
   if (!_lastNote.empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().warning);
      ImGui::TextWrapped(ICON_FA_CIRCLE_INFO "  %s", _lastNote.c_str());
      ImGui::PopStyleColor();
   }
   if (_written >= 0)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().success);
      ImGui::TextWrapped(ICON_FA_CIRCLE_CHECK "  Exported %d files.", _written);
      ImGui::PopStyleColor();
      if (canShowFolder())
      {
         ImGui::SameLine();
         if (ImGui::TextLink("Show folder"))
         {
            showFolder(editor.project().resolve(editor.project().settings.exports.folder));
         }
      }
   }
}

void ExportDialog::drawButtons(Editor& editor)
{
   const float width = theme::px(buttonWidth);
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width * 2 - ImGui::GetStyle().ItemSpacing.x);
   if (ImGui::Button("Close", {width, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (editor.isExporting())
   {
      editor.drawExportProgress();
      return;
   }
   const std::set<std::string> chosen = chosenAnimations(editor);
   ImGui::BeginDisabled(chosen.empty());
   const bool isExportClicked = ui::primaryButton(ICON_FA_FILE_EXPORT "  Export", {width, 0});
   guide_marks::item("export:start");
   if (isExportClicked || (!chosen.empty() && ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::GetIO().WantTextInput))
   {
      editor.exportOnly(chosen);
   }
   ImGui::EndDisabled();
   ui::tooltip(chosen.empty() ? "Tick an animation to export" : "Export the ticked animations", "Enter");
}
