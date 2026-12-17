#include "exporters/aseprite_sheet.h"

#include "exporters/frame_metadata_json.h"
#include "io/project_settings.h"

nlohmann::ordered_json asepriteSheetJson(const std::vector<SheetRow>& rows, const PackedSheet& sheet, const std::string& imageFile)
{
   using Json = nlohmann::ordered_json;
   Json frames = Json::object();
   Json tags = Json::array();
   int index = 0;
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const SheetRow& row = rows[r];
      const int first = index;
      for (size_t f = 0; f < row.frames.size(); ++f)
      {
         const int w = row.cell.width;
         const int h = row.cell.height;
         Json& frame = frames[row.name + " " + std::to_string(f) + ".png"];
         frame = Json{
            {"frame", Json{{"x", static_cast<int>(f) * w}, {"y", sheet.rowY[r]}, {"w", w}, {"h", h}}},
            {"rotated", false},
            {"trimmed", false},
            {"spriteSourceSize", Json{{"x", 0}, {"y", 0}, {"w", w}, {"h", h}}},
            {"sourceSize", Json{{"w", w}, {"h", h}}},
            {"duration", row.durationsMs[f]},
         };
         if (f < row.metadata.size())
         {
            addFrameMetadata(frame, row.metadata[f]);
         }
         ++index;
      }
      // Ping-pong rows are already unrolled, so every tag plays forward.
      tags.push_back(Json{{"name", row.name}, {"from", first}, {"to", index - 1}, {"direction", "forward"}});
   }
   return Json{
      {"frames", frames},
      {"meta",
       Json{
          {"app", "kinetik"},
          {"version", "1.0"},
          {"image", imageFile},
          {"format", "RGBA8888"},
          {"size", Json{{"w", sheet.image.width}, {"h", sheet.image.height}}},
          {"scale", "1"},
          {"frameTags", tags},
       }},
   };
}
