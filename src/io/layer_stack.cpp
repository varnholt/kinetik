#include "io/layer_stack.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace
{
constexpr int opaque = 255;
constexpr const char* mergeTag = "[merge]";
constexpr const char* unnamedLayer = "layer";

struct PixelBox
{
   int left = 0;
   int top = 0;
   int right = 0;  // exclusive
   int bottom = 0;
};

std::optional<PixelBox> drawnPixels(const Image& image)
{
   PixelBox box{image.width, image.height, 0, 0};
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         if (image.at(x, y).a != 0)
         {
            box.left = std::min(box.left, x);
            box.top = std::min(box.top, y);
            box.right = std::max(box.right, x + 1);
            box.bottom = std::max(box.bottom, y + 1);
         }
      }
   }
   if (box.right <= box.left)
   {
      return std::nullopt;
   }
   return box;
}

std::string trimmed(const std::string& text)
{
   const auto first = text.find_first_not_of(" \t");
   if (first == std::string::npos)
   {
      return {};
   }
   const auto last = text.find_last_not_of(" \t");
   return text.substr(first, last - first + 1);
}

bool isMergeGroup(const std::string& group)
{
   return group.find(mergeTag) != std::string::npos;
}

std::string withoutMergeTag(std::string group)
{
   const auto tag = group.find(mergeTag);
   if (tag != std::string::npos)
   {
      group.erase(tag, std::string(mergeTag).size());
   }
   return trimmed(group);
}

// Part names become image file names: characters that are not allowed there become '_'.
std::string fileSafe(const std::string& name)
{
   std::string safe = trimmed(name);
   for (char& c : safe)
   {
      const bool isForbidden = (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) || (static_cast<unsigned char>(c) < ' ');
      if (isForbidden)
      {
         c = '_';
      }
   }
   return safe.empty() ? std::string(unnamedLayer) : safe;
}

// One future part: a single layer, or all layers of a merge group.
struct PartSource
{
   std::string name;
   std::string groupName;  // the innermost group around the part, to tell equal names apart
   std::vector<const StackedLayer*> layers;
};

std::vector<PartSource> collectParts(const std::vector<StackedLayer>& layers)
{
   std::vector<PartSource> parts;
   std::map<std::vector<std::string>, size_t> mergeGroups;  // group path -> part index
   for (const StackedLayer& layer : layers)
   {
      const auto merged = std::ranges::find_if(layer.groups, isMergeGroup);
      if (merged == layer.groups.end())
      {
         parts.push_back({layer.name, layer.groups.empty() ? std::string() : layer.groups.back(), {&layer}});
         continue;
      }
      const std::vector<std::string> path(layer.groups.begin(), merged + 1);
      const auto [it, isNew] = mergeGroups.try_emplace(path, parts.size());
      if (isNew)
      {
         const std::string outer = (merged == layer.groups.begin()) ? std::string() : *(merged - 1);
         parts.push_back({withoutMergeTag(*merged), outer, {}});
      }
      parts[it->second].layers.push_back(&layer);
   }
   return parts;
}

// Draws the layers of a part over each other, in a box around all of them.
DrawnLayer composite(const PartSource& part)
{
   if (part.layers.size() == 1)
   {
      const StackedLayer& only = *part.layers.front();
      return {.name = {}, .image = only.image, .left = only.left, .top = only.top};
   }
   PixelBox box{part.layers.front()->left, part.layers.front()->top, part.layers.front()->left, part.layers.front()->top};
   for (const StackedLayer* layer : part.layers)
   {
      box.left = std::min(box.left, layer->left);
      box.top = std::min(box.top, layer->top);
      box.right = std::max(box.right, layer->left + layer->image.width);
      box.bottom = std::max(box.bottom, layer->top + layer->image.height);
   }
   DrawnLayer drawn;
   drawn.left = box.left;
   drawn.top = box.top;
   drawn.image = Image(box.right - box.left, box.bottom - box.top);
   for (const StackedLayer* layer : part.layers)
   {
      blendOver(layer->image, drawn.image, layer->left - box.left, layer->top - box.top);
   }
   return drawn;
}

std::optional<DrawnLayer> croppedToDrawnPixels(DrawnLayer layer)
{
   const auto box = drawnPixels(layer.image);
   if (!box)
   {
      return std::nullopt;
   }
   layer.image = cropped(layer.image, box->left, box->top, box->right - box->left, box->bottom - box->top);
   layer.left += box->left;
   layer.top += box->top;
   return layer;
}

std::string partKey(const PartSource& part)
{
   return part.groupName + "/" + part.name;
}

bool isSameLook(const DrawnLayer& a, const DrawnLayer& b)
{
   return (a.left == b.left) && (a.top == b.top) && (a.image.width == b.image.width) && (a.image.pixels == b.image.pixels);
}

// Every look of a part that differs from its first frame and from its looks before becomes a
// frame image of the part. A part that is not in the first frame has no part to belong to.
void addLaterFrames(const LayerStack& stack, const std::vector<std::string>& partKeys, LayeredImage& drawing)
{
   std::map<std::string, size_t> partOfKey;
   std::set<std::string> taken;
   std::map<std::string, std::vector<size_t>> looks;  // part name -> its layer and frame images
   for (size_t i = 0; i < partKeys.size(); ++i)
   {
      partOfKey.emplace(partKeys[i], i);
      taken.insert(drawing.layers[i].name);
      looks[drawing.layers[i].name].push_back(i);
   }
   for (size_t frame = 0; frame < stack.laterFrames.size(); ++frame)
   {
      for (const PartSource& part : collectParts(stack.laterFrames[frame]))
      {
         const auto found = partOfKey.find(partKey(part));
         auto drawn = croppedToDrawnPixels(composite(part));
         if ((found == partOfKey.end()) || !drawn)
         {
            continue;
         }
         const std::string base = drawing.layers[found->second].name;
         std::vector<size_t>& known = looks[base];
         if (std::ranges::any_of(known, [&](size_t i) { return isSameLook(drawing.layers[i], *drawn); }))
         {
            continue;
         }
         constexpr size_t firstLaterFrame = 2;  // frames count from 1, as Aseprite shows them
         std::string name = base + "_" + std::to_string(frame + firstLaterFrame);
         for (int number = 2; taken.contains(name); ++number)
         {
            name = base + "_" + std::to_string(frame + firstLaterFrame) + "_" + std::to_string(number);
         }
         taken.insert(name);
         drawn->name = name;
         drawn->frameOf = base;
         known.push_back(drawing.layers.size());
         drawing.layers.push_back(std::move(*drawn));
      }
   }
}

// Equal names get their group's name in front ("arm_left" and "arm_right" for two "arm" layers
// in groups "left" and "right"), and a number if that is not enough.
void makeNamesUnique(std::vector<DrawnLayer>& layers, const std::vector<std::string>& groupNames)
{
   std::map<std::string, int> uses;
   for (const DrawnLayer& layer : layers)
   {
      ++uses[layer.name];
   }
   std::set<std::string> taken;
   for (size_t i = 0; i < layers.size(); ++i)
   {
      std::string name = layers[i].name;
      if ((uses[name] > 1) && !groupNames[i].empty())
      {
         name = fileSafe(groupNames[i]) + "_" + name;
      }
      const std::string base = name;
      for (int number = 2; taken.contains(name); ++number)
      {
         name = base + "_" + std::to_string(number);
      }
      taken.insert(name);
      layers[i].name = name;
   }
}
}  // namespace

void applyOpacity(Image& image, int opacity)
{
   if (opacity >= opaque)
   {
      return;
   }
   for (Rgba& p : image.pixels)
   {
      p.a = static_cast<uint8_t>((p.a * opacity + opaque / 2) / opaque);
   }
}

LayeredImage partsOf(const LayerStack& stack)
{
   LayeredImage result;
   result.width = stack.width;
   result.height = stack.height;
   std::vector<std::string> groupNames;
   std::vector<std::string> partKeys;
   for (const PartSource& part : collectParts(stack.layers))
   {
      auto drawn = croppedToDrawnPixels(composite(part));
      if (!drawn)
      {
         continue;
      }
      drawn->name = fileSafe(part.name);
      result.layers.push_back(std::move(*drawn));
      groupNames.push_back(part.groupName);
      partKeys.push_back(partKey(part));
   }
   makeNamesUnique(result.layers, groupNames);
   addLaterFrames(stack, partKeys, result);
   return result;
}
