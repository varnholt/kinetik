#include "editor/sound_output.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

// Playing through miniaudio, which finds the system's sound interface when the program runs. Its
// decoders are not needed here (see src/io/sound_file.cpp).
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4505 4701 4703)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wall"
#endif
#define MINIAUDIO_IMPLEMENTATION
#define MA_API static
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
// The only name miniaudio shares between files although its functions are static here.
#define ma_atomic_global_lock soundDeviceAtomicLock
#include <miniaudio.h>

namespace
{
// A sound that plays: its own copy of the samples, so the project may drop the clip meanwhile.
struct Voice
{
   std::vector<float> samples;
   SoundGains gains;
   size_t next = 0;
};

class DeviceSoundOutput : public SoundOutput
{
public:
   ~DeviceSoundOutput() override
   {
      if (_isOpen)
      {
         ma_device_uninit(&_device);
      }
   }

   void play(const SoundStart& sound) override
   {
      if ((sound.clip == nullptr) || !open())
      {
         return;
      }
      Voice voice{sound.clip->samples, soundGains(sound.volume, sound.balance)};
      const std::lock_guard lock(_mutex);
      _voices.push_back(std::move(voice));
   }

   void stopAll() override
   {
      const std::lock_guard lock(_mutex);
      _voices.clear();
   }

   void setVolume(float volume) override
   {
      _volume = volume;
   }

private:
   // Opens the loudspeakers with the first sound, so a silent character leaves them alone. A
   // computer without any is asked only once.
   bool open()
   {
      if (_isOpen || _hasFailed)
      {
         return _isOpen;
      }
      ma_device_config config = ma_device_config_init(ma_device_type_playback);
      config.playback.format = ma_format_f32;
      config.playback.channels = soundChannels;
      config.sampleRate = soundSampleRate;
      config.dataCallback = &DeviceSoundOutput::fill;
      config.pUserData = this;
      if (ma_device_init(nullptr, &config, &_device) != MA_SUCCESS)
      {
         _hasFailed = true;
         return false;
      }
      _isOpen = true;
      if (ma_device_start(&_device) != MA_SUCCESS)
      {
         ma_device_uninit(&_device);
         _isOpen = false;
         _hasFailed = true;
      }
      return _isOpen;
   }

   // Called by the system on its own thread; `output` comes cleared.
   static void fill(ma_device* device, void* output, const void*, ma_uint32 count)
   {
      static_cast<DeviceSoundOutput*>(device->pUserData)->mixInto(static_cast<float*>(output), static_cast<size_t>(count) * soundChannels);
   }

   void mixInto(float* output, size_t count)
   {
      const float volume = _volume;
      const std::lock_guard lock(_mutex);
      for (Voice& voice : _voices)
      {
         const size_t available = std::min(count, voice.samples.size() - voice.next);
         for (size_t i = 0; i < available; i += soundChannels)
         {
            output[i] += voice.samples[voice.next + i] * voice.gains.left * volume;
            output[i + 1] += voice.samples[voice.next + i + 1] * voice.gains.right * volume;
         }
         voice.next += available;
      }
      std::erase_if(_voices, [](const Voice& voice) { return voice.next >= voice.samples.size(); });
   }

   ma_device _device{};
   bool _isOpen = false;
   bool _hasFailed = false;
   std::atomic<float> _volume = 1.0f;
   std::mutex _mutex;
   std::vector<Voice> _voices;
};
}  // namespace

std::unique_ptr<SoundOutput> createSoundOutput()
{
   return std::make_unique<DeviceSoundOutput>();
}

#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
