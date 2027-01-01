#include "io/sound_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// The single translation unit that reads sound files: miniaudio decodes WAV and MP3 itself and OGG
// through stb_vorbis, whose declarations must come first. Playing sounds is in the editor
// (src/editor/sound_output_device.cpp), so the command line tool and the tests open no device.
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4505 4701 4703)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wall"
#endif
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#define MA_API static
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>
// stb_vorbis leaves these one-letter names defined
#undef C
#undef L
#undef R

namespace
{
constexpr size_t samplesPerRead = 4096;
constexpr uint32_t wavHeaderSize = 44;
constexpr uint16_t wavPcm = 1;
constexpr uint16_t wavBitsPerSample = 16;
constexpr float wavLoudest = 32767.0f;

void appendText(std::vector<uint8_t>& out, std::string_view text)
{
   out.insert(out.end(), text.begin(), text.end());
}

// A number in the little-endian order of WAV files.
template <typename Number>
void appendNumber(std::vector<uint8_t>& out, Number value)
{
   for (size_t byte = 0; byte < sizeof(Number); ++byte)
   {
      out.push_back(static_cast<uint8_t>((static_cast<uint32_t>(value) >> (byte * 8)) & 0xff));
   }
}
}  // namespace

const std::vector<std::string_view>& soundFileKinds()
{
   static const std::vector<std::string_view> kinds{".wav", ".ogg", ".mp3"};
   return kinds;
}

std::expected<SoundClip, std::string> decodeSound(std::span<const uint8_t> file)
{
   const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, soundChannels, soundSampleRate);
   ma_decoder decoder;
   if (file.empty() || (ma_decoder_init_memory(file.data(), file.size(), &config, &decoder) != MA_SUCCESS))
   {
      return std::unexpected(std::string("not a WAV, OGG or MP3 sound"));
   }
   SoundClip clip;
   std::vector<float> buffer(samplesPerRead * soundChannels);
   ma_uint64 read = 0;
   while ((ma_decoder_read_pcm_frames(&decoder, buffer.data(), samplesPerRead, &read) == MA_SUCCESS) && (read > 0))
   {
      clip.samples.insert(clip.samples.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(read * soundChannels));
   }
   ma_decoder_uninit(&decoder);
   if (clip.samples.empty())
   {
      return std::unexpected(std::string("the sound is empty"));
   }
   return clip;
}

std::vector<uint8_t> wavFile(const SoundClip& clip)
{
   constexpr uint16_t bytesPerSample = wavBitsPerSample / 8;
   const uint32_t dataSize = static_cast<uint32_t>(clip.samples.size() * bytesPerSample);
   std::vector<uint8_t> out;
   out.reserve(wavHeaderSize + dataSize);
   appendText(out, "RIFF");
   appendNumber<uint32_t>(out, wavHeaderSize - 8 + dataSize);
   appendText(out, "WAVEfmt ");
   appendNumber<uint32_t>(out, 16);  // the size of the format that follows
   appendNumber<uint16_t>(out, wavPcm);
   appendNumber<uint16_t>(out, soundChannels);
   appendNumber<uint32_t>(out, soundSampleRate);
   appendNumber<uint32_t>(out, soundSampleRate * soundChannels * bytesPerSample);
   appendNumber<uint16_t>(out, soundChannels * bytesPerSample);
   appendNumber<uint16_t>(out, wavBitsPerSample);
   appendText(out, "data");
   appendNumber<uint32_t>(out, dataSize);
   for (const float sample : clip.samples)
   {
      appendNumber<int16_t>(out, static_cast<int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * wavLoudest)));
   }
   return out;
}

#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
