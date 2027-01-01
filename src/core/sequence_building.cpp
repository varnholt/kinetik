#include "core/sequence_building.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>

#include "core/rig_building.h"

namespace
{
constexpr const char* digitCharacters = "0123456789";
constexpr const char* separators = "_- .";
constexpr size_t longestNumber = 9;  // digits that fit an int
constexpr double placeTolerance = 0.01;
constexpr int firstCopyNumber = 1;
constexpr int copyDigits = 2;

// "flame_01" is the stem "flame_" and the number 1; a name without a number comes before all.
struct NumberedName
{
   std::string stem;
   std::string digits;
   int number = -1;

   // The name without the number and what sets it apart: "flame".
   std::string title() const
   {
      const size_t end = stem.find_last_not_of(separators);
      return (end == std::string::npos) ? stem : stem.substr(0, end + 1);
   }
};

NumberedName split(const std::string& name)
{
   const size_t lastLetter = name.find_last_not_of(digitCharacters);
   const size_t start = (lastLetter == std::string::npos) ? 0 : (lastLetter + 1);
   if ((start == name.size()) || ((name.size() - start) > longestNumber) || (start == 0))
   {
      return {name, {}, -1};
   }
   return {name.substr(0, start), name.substr(start), std::stoi(name.substr(start))};
}

// An image name all images share, and how they are numbered after it.
struct Numbering
{
   std::string base;
   Sequence sequence;
};

// How `images` are numbered when they run on without a gap, as a sequence needs it.
std::optional<Numbering> runningNumbers(const std::vector<std::string>& images)
{
   const NumberedName first = split(images.front());
   if (first.number < 0)
   {
      return std::nullopt;
   }
   for (const int digits : {static_cast<int>(first.digits.size()), 0})
   {
      const Numbering numbering{first.stem, {.count = static_cast<int>(images.size()), .start = first.number, .digits = digits}};
      bool fits = true;
      for (size_t i = 0; fits && (i < images.size()); ++i)
      {
         fits = sequenceImageName(numbering.base, numbering.sequence, static_cast<int>(i)) == images[i];
      }
      if (fits)
      {
         return numbering;
      }
   }
   return std::nullopt;
}

// Numbers nobody uses yet, in the project or its images folder: "flame_01", or "flame_2_01".
Numbering unusedNumbers(const Project& project, const std::string& title, int count)
{
   const Sequence sequence{.count = count, .start = firstCopyNumber, .digits = copyDigits};
   const std::string base = uniqueName(
      title,
      [&](const std::string& candidate)
      {
         for (int i = 0; i < count; ++i)
         {
            const std::string name = sequenceImageName(candidate + "_", sequence, i);
            if ((project.image(name) != nullptr) || std::filesystem::exists(project.spine.imagesFolder / (name + ".png")))
            {
               return true;
            }
         }
         return false;
      }
   );
   return {base + "_", sequence};
}

void copyInto(Image& canvas, const Image& image, int left, int top)
{
   for (int y = 0; y < image.height; ++y)
   {
      for (int x = 0; x < image.width; ++x)
      {
         if ((x + left >= 0) && (x + left < canvas.width) && (y + top >= 0) && (y + top < canvas.height))
         {
            canvas.at(x + left, y + top) = image.at(x, y);
         }
      }
   }
}

bool isSame(double a, double b)
{
   return std::abs(a - b) < placeTolerance;
}

bool isSamePlace(const RegionAttachment& a, const RegionAttachment& b)
{
   return isSame(a.position.x, b.position.x) && isSame(a.position.y, b.position.y) && isSame(a.width, b.width) &&
          isSame(a.height, b.height);
}

// Why `pictures` of `slot` cannot become one sequence, or nothing when they can.
std::optional<std::string> reasonAgainst(const Project& project, int slot, const std::vector<std::string>& pictures)
{
   const Rig& rig = project.spine.rig;
   if (pictures.size() < 2)
   {
      return "A sequence needs at least two pictures with the same name and running numbers, like flame_01 and flame_02";
   }
   const RegionAttachment* first = rig.findAttachment(slot, pictures.front());
   for (const std::string& name : pictures)
   {
      const RegionAttachment* picture = rig.findAttachment(slot, name);
      if (picture == nullptr)
      {
         return rig.slots[slot].name + " has no picture " + name;
      }
      if (picture->sequence)
      {
         return name + " is a sequence already";
      }
      if (picture->mesh)
      {
         return name + " bends; make the part rigid first";
      }
      if (const auto skin = std::ranges::find_if(rig.skins, [&](const Skin& s) { return s.find(slot, name) != nullptr; });
          skin != rig.skins.end())
      {
         return "The skin " + skin->name + " has its own " + name + "; remove it from the skin first";
      }
      const Image* image = project.image(picture->imageBase());
      if ((image == nullptr) || image->isEmpty())
      {
         return "The image of " + name + " is missing";
      }
      if (!isSame(picture->rotation, first->rotation) || !isSame(picture->scale.x, first->scale.x) ||
          !isSame(picture->scale.y, first->scale.y))
      {
         return name + " is turned or scaled differently from " + first->name;
      }
   }
   return std::nullopt;
}

// Copies of the pictures on one size that holds them all where they are; `placed` gets its place.
Numbering
copyOntoOneSize(Project& project, const std::string& title, const std::vector<RegionAttachment>& pictures, RegionAttachment& placed)
{
   // Places relative to the first picture, in its own turned and scaled space, in image pixels.
   const RegionAttachment first = pictures.front();
   const Affine space = Affine::fromTransform(first.position, first.rotation, first.scale);
   const double density = (first.width > 0) ? (project.image(first.imageBase())->width / first.width) : 1.0;
   std::vector<Vec2> corners;  // top left, y down
   Vec2 low{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
   Vec2 high{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
   for (const RegionAttachment& picture : pictures)
   {
      const Image& image = *project.image(picture.imageBase());
      const Vec2 middle = space.inverse().apply(picture.position);
      const Vec2 corner{(middle.x * density) - (image.width / 2.0), (-middle.y * density) - (image.height / 2.0)};
      corners.push_back(corner);
      low = {std::min(low.x, corner.x), std::min(low.y, corner.y)};
      high = {std::max(high.x, corner.x + image.width), std::max(high.y, corner.y + image.height)};
   }
   const int width = static_cast<int>(std::ceil(high.x - low.x - placeTolerance));
   const int height = static_cast<int>(std::ceil(high.y - low.y - placeTolerance));
   const Numbering numbering = unusedNumbers(project, title, static_cast<int>(pictures.size()));
   for (size_t i = 0; i < pictures.size(); ++i)
   {
      Image canvas(width, height);
      const Vec2 at = corners[i] - low;
      copyInto(canvas, *project.image(pictures[i].imageBase()), static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y)));
      project.setImage(sequenceImageName(numbering.base, numbering.sequence, static_cast<int>(i)), std::move(canvas));
   }
   placed.position = space.apply({(low.x + (width / 2.0)) / density, -(low.y + (height / 2.0)) / density});
   placed.width = width / density;
   placed.height = height / density;
   return numbering;
}

// Keys and poses that showed one of `pictures` show that image of the sequence `name` instead.
void showInSequence(Project& project, int slot, const std::vector<std::string>& pictures, const std::string& name)
{
   const DeformTarget target{defaultSkinName, slot, name};
   auto indexOf = [&pictures](const AttachmentName& shown)
   {
      const auto it = shown ? std::ranges::find(pictures, *shown) : pictures.end();
      return (it == pictures.end()) ? -1 : static_cast<int>(it - pictures.begin());
   };
   for (Animation& animation : project.spine.animations)
   {
      const auto shown = animation.attachments.find(slot);
      if (shown == animation.attachments.end())
      {
         continue;
      }
      for (auto& key : shown->second)
      {
         if (const int index = indexOf(key.value); index >= 0)
         {
            key.value = name;
            setKey(animation.sequences[target], key.frame, SequenceKey{SequenceMode::Hold, index, 1});
         }
      }
   }
   for (SavedPose& saved : project.poses)
   {
      if (slot >= static_cast<int>(saved.pose.attachments.size()))
      {
         continue;
      }
      if (const int index = indexOf(saved.pose.attachments[slot]); index >= 0)
      {
         saved.pose.attachments[slot] = name;
         saved.pose.sequenceIndices[target] = index;
      }
   }
}
}  // namespace

std::vector<std::string> numberedNames(const std::vector<std::string>& names)
{
   std::map<std::string, std::vector<std::string>> byTitle;
   for (const std::string& name : names)
   {
      byTitle[split(name).title()].push_back(name);
   }
   std::vector<std::string> largest;
   for (auto& [title, members] : byTitle)
   {
      if ((members.size() >= 2) && (members.size() > largest.size()))
      {
         largest = members;
      }
   }
   std::ranges::stable_sort(largest, {}, [](const std::string& name) { return split(name).number; });
   return largest;
}

std::vector<std::string> numberedPictures(const Rig& rig, int slot)
{
   std::vector<std::string> names;
   for (const RegionAttachment& picture : rig.slots[slot].attachments)
   {
      if (!picture.sequence)
      {
         names.push_back(picture.name);
      }
   }
   return numberedNames(names);
}

std::expected<std::string, std::string> makeSequence(Project& project, int slot, const std::vector<std::string>& pictures)
{
   if (const std::optional<std::string> reason = reasonAgainst(project, slot, pictures))
   {
      return std::unexpected(*reason);
   }
   SlotData& data = project.spine.rig.slots[slot];
   std::vector<RegionAttachment> parts;
   std::vector<std::string> images;
   for (const std::string& name : pictures)
   {
      parts.push_back(*project.spine.rig.findAttachment(slot, name));
      images.push_back(parts.back().imageBase());
   }
   RegionAttachment sequence = parts.front();
   const Image& firstImage = *project.image(images.front());
   const bool isOneSize = std::ranges::all_of(
      parts,
      [&](const RegionAttachment& part)
      {
         const Image& image = *project.image(part.imageBase());
         return isSamePlace(part, parts.front()) && (image.width == firstImage.width) && (image.height == firstImage.height);
      }
   );
   const std::string title = split(pictures.front()).title();
   const std::optional<Numbering> running = isOneSize ? runningNumbers(images) : std::nullopt;
   const Numbering numbering = running ? *running : copyOntoOneSize(project, split(images.front()).title(), parts, sequence);
   const auto isPart = [&pictures](const std::string& name) { return std::ranges::find(pictures, name) != pictures.end(); };
   sequence.name = uniqueName(
      title, [&](const std::string& name) { return !isPart(name) && (project.spine.rig.findAttachment(slot, name) != nullptr); }
   );
   sequence.path = numbering.base;
   sequence.sequence = numbering.sequence;
   if (data.setupAttachment && isPart(*data.setupAttachment))
   {
      sequence.sequence->setupIndex = static_cast<int>(std::ranges::find(pictures, *data.setupAttachment) - pictures.begin());
      data.setupAttachment = sequence.name;
   }
   const auto place = std::ranges::find(data.attachments, pictures.front(), &RegionAttachment::name);
   *place = sequence;
   std::erase_if(data.attachments, [&](const RegionAttachment& picture) { return !picture.sequence && isPart(picture.name); });
   showInSequence(project, slot, pictures, sequence.name);
   return sequence.name;
}

std::expected<int, std::string> addSequencePart(Project& project, std::vector<NamedImage> images, Vec2 centre)
{
   std::vector<std::string> names;
   int width = 0;
   int height = 0;
   for (const NamedImage& image : images)
   {
      names.push_back(image.first);
      width = std::max(width, image.second.width);
      height = std::max(height, image.second.height);
   }
   const std::vector<std::string> ordered = numberedNames(names);
   if ((images.size() < 2) || (ordered.size() != images.size()))
   {
      return std::unexpected("A sequence needs at least two pictures with the same name and running numbers, like flame_01 and flame_02");
   }
   const std::string title = split(ordered.front()).title();
   const auto isFree = [&project](const std::string& name)
   { return (project.image(name) == nullptr) && !std::filesystem::exists(project.spine.imagesFolder / (name + ".png")); };
   const std::optional<Numbering> running = runningNumbers(ordered);
   const bool canKeepNames = running && std::ranges::all_of(ordered, isFree);
   const Numbering numbering = canKeepNames ? *running : unusedNumbers(project, title, static_cast<int>(ordered.size()));
   for (size_t i = 0; i < ordered.size(); ++i)
   {
      const Image& image = std::ranges::find(images, ordered[i], &NamedImage::first)->second;
      Image canvas(width, height);
      copyInto(canvas, image, (width - image.width) / 2, (height - image.height) / 2);
      project.setImage(sequenceImageName(numbering.base, numbering.sequence, static_cast<int>(i)), std::move(canvas));
   }
   Rig& rig = project.spine.rig;
   const int slot = addPart(project, title, width, height, centre);
   RegionAttachment& picture = rig.slots[slot].attachments.front();
   picture.path = numbering.base;
   picture.sequence = numbering.sequence;
   return slot;
}

std::optional<SequenceKey> firstKeyInEveryAnimation(const Project& project, const DeformTarget& sequence)
{
   std::optional<SequenceKey> first;
   for (const Animation& animation : project.spine.animations)
   {
      const auto keys = animation.sequences.find(sequence);
      if ((keys == animation.sequences.end()) || keys->second.empty() || (keys->second.front().frame != 0) ||
          (first && !(*first == keys->second.front().value)))
      {
         return std::nullopt;
      }
      first = keys->second.front().value;
   }
   return first;
}

void playInEveryAnimation(Project& project, const DeformTarget& sequence, const SequenceKey& key)
{
   for (Animation& animation : project.spine.animations)
   {
      setKey(animation.sequences[sequence], 0, key);
   }
}
