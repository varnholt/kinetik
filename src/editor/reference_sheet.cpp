#include "editor/reference_sheet.h"

#include <cmath>
#include <fstream>

#include <nlohmann/json.hpp>

bool ReferenceSheet::load(const std::filesystem::path& sheet, const std::filesystem::path& animations)
{
   _sheet = {};
   _names.clear();
   _entries.clear();
   _cache.clear();
   auto image = loadPng(sheet);
   std::ifstream in(animations);
   if (!image || !in)
   {
      return false;
   }
   const nlohmann::json list = nlohmann::json::parse(in, nullptr, false);
   if (list.is_discarded() || !list.is_object())
   {
      return false;
   }
   _sheet = std::move(*image);
   const std::string sheetName = sheet.filename().string();
   for (const auto& [name, a] : list.items())
   {
      const std::string texture = a.value("texture", "");
      if (std::filesystem::path(texture).filename().string() != sheetName)
      {
         continue;
      }
      Entry e;
      e.x = a["frame_offset"][0].get<int>();
      e.y = a["frame_offset"][1].get<int>();
      e.width = a["frame_size"][0].get<int>();
      e.height = a["frame_size"][1].get<int>();
      e.count = a.value("sprite_count", 1);
      e.origin = {a["origin"][0].get<double>(), a["origin"][1].get<double>()};
      e.durationsMs = a.value("frame_durations", std::vector<int>{});
      _entries[name] = e;
      _names.push_back(name);
   }
   return true;
}

const ReferenceAnimation* ReferenceSheet::animation(const std::string& name)
{
   if (const auto cached = _cache.find(name); cached != _cache.end())
   {
      return &cached->second;
   }
   const auto it = _entries.find(name);
   if (it == _entries.end())
   {
      return nullptr;
   }
   const Entry& e = it->second;
   ReferenceAnimation a;
   a.name = name;
   a.origin = e.origin;
   a.durationsMs = e.durationsMs;
   for (int i = 0; i < e.count; ++i)
   {
      a.frames.push_back(cropped(_sheet, e.x + i * e.width, e.y, e.width, e.height));
   }
   return &(_cache[name] = std::move(a));
}

Vec2 referenceOffsetInCell(const ReferenceAnimation& reference, Vec2 cellOrigin)
{
   // In float, as the editor draws with it.
   const float x = std::floor(static_cast<float>(cellOrigin.x)) - static_cast<float>(reference.origin.x);
   const float y = std::floor(static_cast<float>(cellOrigin.y)) - static_cast<float>(reference.origin.y);
   return {x, y};
}
