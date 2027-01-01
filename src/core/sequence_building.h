#pragma once

#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/image.h"
#include "core/project.h"

// Making sequence pictures (one picture that plays numbered images) from single pictures: a part
// that switches between flame_01, flame_02, ..., or picture files.

// The names that carry one name with a running number ("flame_01", "flame_02"; also "mouth",
// "mouth_2"), by their number: the largest such set, or none when there are not two.
std::vector<std::string> numberedNames(const std::vector<std::string>& names);

// The pictures of `slot` that can become a sequence: its numbered ones that are no sequence yet.
std::vector<std::string> numberedPictures(const Rig& rig, int slot);

// Turns `pictures` of `slot`, in this order, into one sequence picture and returns its name, or
// says why not. Nothing changes its look: keys and poses that showed one of the pictures show that
// image of the sequence. Pictures of different sizes or places get copies of one size.
std::expected<std::string, std::string> makeSequence(Project& project, int slot, const std::vector<std::string>& pictures);

using NamedImage = std::pair<std::string, Image>;

// Adds a part at `centre` that plays `images` in the order of their numbers, and returns its slot,
// or says why not. Smaller images are centred on the size of the largest.
std::expected<int, std::string> addSequencePart(Project& project, std::vector<NamedImage> images, Vec2 centre);

// How the sequence starts out in the animations: the key on their first frame, when all have the
// same one. None: some animation has another one, or there is no animation.
std::optional<SequenceKey> firstKeyInEveryAnimation(const Project& project, const DeformTarget& sequence);

// Sets the key on the first frame of every animation, so the images play in all of them.
void playInEveryAnimation(Project& project, const DeformTarget& sequence, const SequenceKey& key);
