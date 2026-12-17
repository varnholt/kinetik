#pragma once

// The member `key` of a JSON object, or an empty object when the member is missing.
//
// json.value(key, Json::object()) returns a copy. A range-for over value(...).items() then walks a
// view into that copy, which is gone before the loop body runs: undefined behaviour that crashes
// with GCC and Clang. This returns a reference instead, so the loop is safe.
template <typename JsonType>
const JsonType& memberOrEmptyObject(const JsonType& json, const char* key)
{
   static const JsonType emptyObject = JsonType::object();
   if (!json.is_object())
   {
      return json.at(key);  // throws, as value() does for anything but an object
   }
   const auto member = json.find(key);
   return (member != json.end()) ? *member : emptyObject;
}
