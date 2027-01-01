#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/sound.h"

// Sound files of events: WAV, OGG (Vorbis) and MP3.

// The kinds of sound files events can use (".wav").
const std::vector<std::string_view>& soundFileKinds();

// The samples of a sound file's bytes, or why it cannot be read.
std::expected<SoundClip, std::string> decodeSound(std::span<const uint8_t> file);

// The clip as the bytes of a 16-bit WAV file.
std::vector<uint8_t> wavFile(const SoundClip& clip);
