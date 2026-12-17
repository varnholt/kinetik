#include "exporters/engine_spriteset.h"

#include <algorithm>

#include "exporters/frame_metadata_json.h"

nlohmann::ordered_json engineAnimationsJson(const std::vector<SheetRow>& rows, const PackedSheet& sheet, const std::string& texture)
{
   using Json = nlohmann::ordered_json;
   Json out = Json::object();
   for (size_t r = 0; r < rows.size(); ++r)
   {
      const SheetRow& row = rows[r];
      out[row.name] = Json{
         {"frame_durations", row.durationsMs},
         {"frame_offset", Json::array({0, sheet.rowY[r]})},
         {"frame_size", Json::array({row.cell.width, row.cell.height})},
         {"origin", Json::array({row.cell.origin.x, row.cell.origin.y})},
         {"sprite_count", row.frames.size()},
         {"texture", texture},
      };
      if (std::ranges::any_of(row.metadata, [](const FrameMetadata& m) { return !m.isEmpty(); }))
      {
         Json events = Json::array();
         Json hitboxes = Json::array();
         for (const FrameMetadata& metadata : row.metadata)
         {
            events.push_back(eventsJson(metadata.events));
            hitboxes.push_back(hitboxesJson(metadata.hitboxes));
         }
         out[row.name]["frame_events"] = events;
         out[row.name]["frame_hitboxes"] = hitboxes;
      }
   }
   return out;
}
