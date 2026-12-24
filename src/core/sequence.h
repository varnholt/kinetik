#pragma once

#include <array>
#include <string>

// A picture that plays a list of images (Spine 4.2's sequence attachment): a flame, a blinking
// eye, a spinning coin. The images are named after the picture's image with a running number:
// "coin" with start 1 and two digits shows "coin01", "coin02", ...
struct Sequence
{
   int count = 1;       // how many images
   int start = 1;       // the number of the first image
   int digits = 0;      // the number is padded with zeros to this many digits
   int setupIndex = 0;  // the image shown without animation, from 0

   friend bool operator==(const Sequence&, const Sequence&) = default;
};

// The image name of picture `index` (from 0) of a sequence on the image `base`.
std::string sequenceImageName(const std::string& base, const Sequence& sequence, int index);

// How a sequence key plays the images from its frame on, as in Spine.
enum class SequenceMode
{
   Hold,  // shows `index` until the next key
   Once,  // plays forward from `index` and stops at the last image
   Loop,
   PingPong,
   OnceReverse,
   LoopReverse,
   PingPongReverse,
};

constexpr std::array sequenceModes{
   SequenceMode::Hold,
   SequenceMode::Once,
   SequenceMode::Loop,
   SequenceMode::PingPong,
   SequenceMode::OnceReverse,
   SequenceMode::LoopReverse,
   SequenceMode::PingPongReverse,
};

// Spine's names: hold, once, loop, pingpong, onceReverse, loopReverse, pingpongReverse.
const char* sequenceModeName(SequenceMode mode);
SequenceMode sequenceModeNamed(const std::string& name);

// A key of a sequence: which image shows from the key's frame on, and how it plays from there.
struct SequenceKey
{
   SequenceMode mode = SequenceMode::Hold;
   int index = 0;     // the image at the key, from 0
   double delay = 1;  // frames each image shows while playing

   friend bool operator==(const SequenceKey&, const SequenceKey&) = default;
};

// Sequence keys do not blend: the earlier key holds until the next one.
SequenceKey interpolate(const SequenceKey& a, const SequenceKey& b, double t);

// The image (from 0) a key shows `framesSinceKey` frames after its frame, for `count` images.
int sequenceIndexAt(const SequenceKey& key, int count, double framesSinceKey);
