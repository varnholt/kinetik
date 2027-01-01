#pragma once

#include <memory>

#include "core/sound.h"

// Where the editor's sounds come out. Only the editor window has one: agents, tests and recordings
// work in silence.
class SoundOutput
{
public:
   virtual ~SoundOutput() = default;

   // Starts a sound next to the ones that still play.
   virtual void play(const SoundStart& sound) = 0;
   virtual void stopAll() = 0;
   // How loud everything plays, 0 to 1.
   virtual void setVolume(float volume) = 0;
};

// Looks like loudspeakers and plays nothing: screenshots and recordings of the editor show its
// sound controls without making a noise.
class SilentSoundOutput : public SoundOutput
{
public:
   void play(const SoundStart&) override
   {
   }
   void stopAll() override
   {
   }
   void setVolume(float) override
   {
   }
};

// The system's loudspeakers, opened with the first sound; null where Kinetik cannot play sounds
// (the browser page).
std::unique_ptr<SoundOutput> createSoundOutput();
