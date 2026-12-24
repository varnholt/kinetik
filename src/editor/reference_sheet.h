#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/affine.h"
#include "core/image.h"

// Frames of the game's own sprite sheet, described by an animation list in the engine's
// format (frame_offset, frame_size, origin, sprite_count). Shown next to the character so new
// frames can be matched against hand-drawn ones.
struct ReferenceAnimation
{
   std::string name;
   std::vector<Image> frames;
   std::vector<int> durationsMs;
   Vec2 origin;
};

// Where the reference frame's top-left corner lies in a sprite cell, in sprite pixels, so that
// its origin meets the cell's origin (the cell's rounded down to whole pixels).
Vec2 referenceOffsetInCell(const ReferenceAnimation& reference, Vec2 cellOrigin);

class ReferenceSheet
{
public:
   bool load(const std::filesystem::path& sheet, const std::filesystem::path& animations);

   bool isLoaded() const
   {
      return !_sheet.isEmpty();
   }

   const std::vector<std::string>& names() const
   {
      return _names;
   }

   // Animations whose texture is the loaded sheet.
   const ReferenceAnimation* animation(const std::string& name);

private:
   struct Entry
   {
      int x = 0;
      int y = 0;
      int width = 0;
      int height = 0;
      int count = 0;
      Vec2 origin;
      std::vector<int> durationsMs;
   };

   Image _sheet;
   std::vector<std::string> _names;
   std::map<std::string, Entry> _entries;
   std::map<std::string, ReferenceAnimation> _cache;
};
