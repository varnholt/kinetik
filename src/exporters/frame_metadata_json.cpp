#include "exporters/frame_metadata_json.h"

using Json = nlohmann::ordered_json;

Json eventsJson(const std::vector<FrameEvent>& events)
{
   Json out = Json::array();
   for (const FrameEvent& event : events)
   {
      Json e{{"name", event.name}};
      if (event.value.intValue != 0)
      {
         e["int"] = event.value.intValue;
      }
      if (event.value.floatValue != 0.0)
      {
         e["float"] = event.value.floatValue;
      }
      if (!event.value.stringValue.empty())
      {
         e["string"] = event.value.stringValue;
      }
      out.push_back(e);
   }
   return out;
}

Json hitboxesJson(const std::vector<FrameHitbox>& hitboxes)
{
   Json out = Json::array();
   for (const FrameHitbox& hitbox : hitboxes)
   {
      Json points = Json::array();
      for (const Vec2& point : hitbox.points)
      {
         points.push_back(Json::array({point.x, point.y}));
      }
      out.push_back(Json{{"name", hitbox.name}, {"points", points}});
   }
   return out;
}

void addFrameMetadata(Json& frame, const FrameMetadata& metadata)
{
   if (!metadata.events.empty())
   {
      frame["events"] = eventsJson(metadata.events);
   }
   if (!metadata.hitboxes.empty())
   {
      frame["hitboxes"] = hitboxesJson(metadata.hitboxes);
   }
}
