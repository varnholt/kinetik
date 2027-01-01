#include "core/sound.h"

#include <algorithm>
#include <cmath>

namespace
{
size_t samplesIn(double seconds)
{
   return static_cast<size_t>(std::llround(std::max(0.0, seconds) * soundSampleRate));
}
}  // namespace

std::vector<float> soundPeaks(const SoundClip& clip)
{
   constexpr size_t samplesPerPeak = static_cast<size_t>(soundSampleRate / soundPeaksPerSecond) * soundChannels;
   std::vector<float> peaks((clip.samples.size() + samplesPerPeak - 1) / samplesPerPeak, 0.0f);
   for (size_t i = 0; i < clip.samples.size(); ++i)
   {
      float& peak = peaks[i / samplesPerPeak];
      peak = std::max(peak, std::min(1.0f, std::abs(clip.samples[i])));
   }
   return peaks;
}

SoundGains soundGains(double volume, double balance)
{
   const double loudness = std::max(0.0, volume);
   const double side = std::clamp(balance, -1.0, 1.0);
   return {static_cast<float>(loudness * std::min(1.0, 1.0 - side)), static_cast<float>(loudness * std::min(1.0, 1.0 + side))};
}

std::vector<SoundStart> soundsOnFrame(const Rig& rig, const Animation& animation, int frame, const SoundLookup& lookup)
{
   std::vector<SoundStart> sounds;
   for (const auto& [event, keys] : animation.events)
   {
      const auto key = std::ranges::find(keys, frame, &Key<EventValue>::frame);
      const std::string& name = rig.events[static_cast<size_t>(event)].audio;
      if ((key == keys.end()) || name.empty())
      {
         continue;
      }
      if (const SoundClip* clip = lookup(name))
      {
         sounds.push_back({0, clip, key->value.volume, key->value.balance});
      }
   }
   return sounds;
}

std::vector<SoundStart> soundsOfPlayback(
   const Rig& rig,
   const Animation& animation,
   const std::vector<int>& shownFrames,
   double frameMilliseconds,
   const SoundLookup& lookup
)
{
   std::vector<SoundStart> sounds;
   for (size_t i = 0; i < shownFrames.size(); ++i)
   {
      const bool isHeld = (i > 0) && (shownFrames[i] == shownFrames[i - 1]);
      if (isHeld)
      {
         continue;
      }
      for (SoundStart sound : soundsOnFrame(rig, animation, shownFrames[i], lookup))
      {
         sound.seconds = static_cast<double>(i) * frameMilliseconds / millisecondsPerSecond;
         sounds.push_back(sound);
      }
   }
   return sounds;
}

SoundClip mixSounds(const std::vector<SoundStart>& sounds, double seconds)
{
   SoundClip track;
   const size_t length = samplesIn(seconds);
   track.samples.assign(length * soundChannels, 0.0f);
   for (const SoundStart& sound : sounds)
   {
      const size_t start = samplesIn(sound.seconds);
      if ((sound.clip == nullptr) || (start >= length))
      {
         continue;
      }
      const SoundGains gains = soundGains(sound.volume, sound.balance);
      const size_t count = std::min(sound.clip->length(), length - start);
      for (size_t i = 0; i < count; ++i)
      {
         track.samples[(start + i) * soundChannels] += sound.clip->samples[i * soundChannels] * gains.left;
         track.samples[(start + i) * soundChannels + 1] += sound.clip->samples[i * soundChannels + 1] * gains.right;
      }
   }
   for (float& sample : track.samples)
   {
      sample = std::clamp(sample, -1.0f, 1.0f);
   }
   return track;
}
