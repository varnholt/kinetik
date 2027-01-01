#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "core/animation.h"
#include "core/rig.h"

// Sounds of events as samples: what plays when in an animation, mixing it into one track, and the
// outline the timeline draws. Reading sound files is in io/sound_file.h.

constexpr int soundSampleRate = 48000;
constexpr int soundChannels = 2;

// A decoded sound: left and right samples in turn, at soundSampleRate.
struct SoundClip
{
   std::vector<float> samples;

   size_t length() const  // in samples per channel
   {
      return samples.size() / soundChannels;
   }

   double seconds() const
   {
      return static_cast<double>(length()) / soundSampleRate;
   }
};

// The loudest level (0 to 1) of each 1/soundPeaksPerSecond of the clip.
constexpr int soundPeaksPerSecond = 100;
std::vector<float> soundPeaks(const SoundClip& clip);

// How loud a sound plays on the left and the right. `volume` 1 is as recorded; `balance` runs from
// -1 (left only) over 0 (both) to 1 (right only).
struct SoundGains
{
   float left = 1;
   float right = 1;
};
SoundGains soundGains(double volume, double balance);

// A sound that starts at a moment of a track.
struct SoundStart
{
   double seconds = 0;
   const SoundClip* clip = nullptr;
   double volume = 1;
   double balance = 0;
};

// The clip of the sound named in an event, or null when it cannot be played.
using SoundLookup = std::function<const SoundClip*(const std::string&)>;

// The sounds of the events that fire on `frame`, all starting at 0 seconds.
std::vector<SoundStart> soundsOnFrame(const Rig& rig, const Animation& animation, int frame, const SoundLookup& lookup);

// The sounds heard while the frames of `shownFrames` (frames of `animation`) play one after the
// other. A frame that is held, as the last one of an animation that plays once, fires once.
std::vector<SoundStart> soundsOfPlayback(
   const Rig& rig,
   const Animation& animation,
   const std::vector<int>& shownFrames,
   double frameMilliseconds,
   const SoundLookup& lookup
);

// One track of `seconds` with all the sounds; what is longer is cut off at its end.
SoundClip mixSounds(const std::vector<SoundStart>& sounds, double seconds);
