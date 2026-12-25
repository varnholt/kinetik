#include "editor/example_gallery.h"

#include <algorithm>
#include <cctype>
#include <chrono>

#include <imgui.h>

#include "editor/theme.h"
#include "editor/widgets.h"
#include "io/executable_folder.h"

namespace
{
constexpr float tileSize = 88.0f;    // the picture's square
constexpr float tileGap = 8.0f;      // between tiles, across and down
constexpr float tilePadding = 6.0f;  // between the tile's edge and its picture
constexpr float tileRounding = 6.0f;

ImVec2 fittedSize(const Texture& texture, float side)
{
   const float scale = side / static_cast<float>(std::max(texture.width(), texture.height()));
   return {texture.width() * scale, texture.height() * scale};
}
}  // namespace

std::vector<std::filesystem::path> defaultExampleFolders()
{
   std::vector<std::filesystem::path> folders{executableFolder() / "examples"};
#ifdef SOURCE_EXAMPLES_FOLDER
   folders.emplace_back(SOURCE_EXAMPLES_FOLDER);
#endif
   return folders;
}

std::string exampleTitle(const Example& example)
{
   std::string title = example.name;
   std::ranges::replace(title, '_', ' ');
   if (!title.empty())
   {
      title.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(title.front())));
   }
   return title;
}

ExampleGallery::ExampleGallery(std::vector<Example> examples) : _examples(std::move(examples))
{
}

void ExampleGallery::startRenders(int size)
{
   for (const Example& example : _examples)
   {
      _thumbnails.push_back({std::async(std::launch::async, [example, size] { return exampleThumbnail(example, size); }), Texture{}});
   }
}

const Texture* ExampleGallery::thumbnail(size_t index)
{
   Thumbnail& thumbnail = _thumbnails[index];
   if (thumbnail.render.valid() && (thumbnail.render.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
   {
      const Image image = thumbnail.render.get();
      if (!image.isEmpty())
      {
         thumbnail.texture.upload(image);
      }
   }
   return thumbnail.texture.isEmpty() ? nullptr : &thumbnail.texture;
}

int ExampleGallery::tilesPerRow(float width) const
{
   return std::max(1, static_cast<int>((width + theme::px(tileGap)) / theme::px(tileSize + tileGap)));
}

float ExampleGallery::tilesHeight(float width) const
{
   const int perRow = tilesPerRow(width);
   const int rows = (static_cast<int>(_examples.size()) + perRow - 1) / perRow;
   const float tileHeight = theme::px(tileSize) + ImGui::GetTextLineHeightWithSpacing();
   return rows * (tileHeight + theme::px(tileGap));
}

const Example* ExampleGallery::drawTiles(float width)
{
   if (_thumbnails.empty())
   {
      startRenders(static_cast<int>(theme::px(tileSize - 2 * tilePadding)));
   }
   const int perRow = tilesPerRow(width);
   const ImVec2 tile{theme::px(tileSize), theme::px(tileSize) + ImGui::GetTextLineHeightWithSpacing()};
   const float pictureSide = theme::px(tileSize - 2 * tilePadding);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const Example* clicked = nullptr;
   for (size_t i = 0; i < _examples.size(); ++i)
   {
      const Example& example = _examples[i];
      if ((i % perRow) != 0)
      {
         ImGui::SameLine(0, theme::px(tileGap));
      }
      ImGui::PushID(example.name.c_str());
      if (ImGui::InvisibleButton("##example", tile))
      {
         clicked = &example;
      }
      const std::string tip = "Open " + exampleTitle(example) + ". Saving asks where to keep your copy; the example stays as it is.";
      ui::tooltip(tip.c_str());
      const ImVec2 min = ImGui::GetItemRectMin();
      const ImVec2 max = ImGui::GetItemRectMax();
      const ImVec4& background = ImGui::IsItemHovered() ? theme::colors().fieldHovered : theme::colors().raisedBackground;
      draw->AddRectFilled(min, max, theme::color(background), theme::px(tileRounding));
      if (const Texture* picture = thumbnail(i))
      {
         const ImVec2 size = fittedSize(*picture, pictureSide);
         const ImVec2 corner{min.x + (tile.x - size.x) * 0.5f, min.y + theme::px(tilePadding) + (pictureSide - size.y) * 0.5f};
         draw->AddImage(picture->id(), corner, {corner.x + size.x, corner.y + size.y});
      }
      const std::string title = exampleTitle(example);
      const float textWidth = ImGui::CalcTextSize(title.c_str()).x;
      draw->AddText(
         {min.x + (tile.x - textWidth) * 0.5f, max.y - ImGui::GetTextLineHeightWithSpacing()},
         theme::color(theme::colors().text),
         title.c_str()
      );
      ImGui::PopID();
   }
   return clicked;
}
