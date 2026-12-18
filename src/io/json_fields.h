#pragma once

#include <map>
#include <string>

#include <nlohmann/json.hpp>

// Reading and writing single fields of Spine JSON entries, shared by the Spine readers and writers.

// The number `key` of `j`, or `fallback` when it is missing or not a number.
inline double numberOr(const nlohmann::ordered_json& j, const char* key, double fallback)
{
   const auto it = j.find(key);
   return ((it != j.end()) && it->is_number()) ? it->get<double>() : fallback;
}

// Writes a field only where it differs from what the file already means, so untouched
// entries keep their exact text (explicit defaults stay, absent ones stay absent).
template <typename Value>
void writeIfChanged(nlohmann::ordered_json& out, const char* key, Value value, Value neutral)
{
   const Value current = out.contains(key) ? out[key].template get<Value>() : neutral;
   if (current == value)
   {
      return;
   }
   if (value == neutral)
   {
      out.erase(key);
      return;
   }
   out[key] = value;
}

// The entries of a named list ("bones", "slots") by name, so fields the editor does not know survive.
inline std::map<std::string, nlohmann::ordered_json> entriesByName(const nlohmann::ordered_json& list)
{
   std::map<std::string, nlohmann::ordered_json> entries;
   if (list.is_array())
   {
      for (const auto& entry : list)
      {
         entries[entry.value("name", "")] = entry;
      }
   }
   return entries;
}

// The entry `name` of a list read by entriesByName, or a new one that holds only the name.
inline nlohmann::ordered_json entryNamed(const std::map<std::string, nlohmann::ordered_json>& entries, const std::string& name)
{
   const auto it = entries.find(name);
   return (it != entries.end()) ? it->second : nlohmann::ordered_json{{"name", name}};
}
