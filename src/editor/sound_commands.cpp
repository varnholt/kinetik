#include "editor/editor.h"
#include "io/file_bytes.h"

// The sounds of events: picking them, hearing them while the animation plays or a frame is shown,
// and how loud the editor plays them.

void Editor::setSoundOutput(std::unique_ptr<SoundOutput> output)
{
   _soundOutput = std::move(output);
   applySoundSettings();
}

bool Editor::canPlaySounds() const
{
   return _soundOutput != nullptr;
}

void Editor::setSoundSettings(const SoundSettings& settings)
{
   if (settings == _userSettings.sound)
   {
      return;
   }
   _userSettings.sound = settings;
   applySoundSettings();
   saveUserSettings();
}

void Editor::applySoundSettings()
{
   if (_soundOutput)
   {
      _soundOutput->setVolume(_userSettings.sound.isMuted ? 0.0f : _userSettings.sound.volume);
   }
}

std::expected<std::string, std::string> Editor::takeInSound(const std::filesystem::path& file)
{
   auto bytes = readFileBytes(file);
   if (!bytes)
   {
      return std::unexpected("Cannot open " + file.string());
   }
   return _project->addSound(file.filename().string(), std::move(*bytes));
}

void Editor::setEventSound(const std::string& event, const std::string& sound)
{
   const int index = hasProject() ? rig().findEvent(event) : -1;
   if ((index < 0) || (rig().events[static_cast<size_t>(index)].audio == sound))
   {
      return;
   }
   edit("sound of " + event, [&] { _project->spine.rig.events[static_cast<size_t>(index)].audio = sound; });
}

void Editor::playSound(const std::string& sound, const EventValue& value)
{
   const SoundClip* clip = _project->soundClip(sound);
   if (!_soundOutput || (clip == nullptr))
   {
      return;
   }
   _soundOutput->stopAll();
   _soundOutput->play({0, clip, value.volume, value.balance});
}

void Editor::playEventSounds(int frame)
{
   const Animation* a = animation();
   if (!_soundOutput || (a == nullptr) || _userSettings.sound.isMuted)
   {
      return;
   }
   for (const SoundStart& sound : soundsOnFrame(rig(), *a, frame, [this](const std::string& name) { return _project->soundClip(name); }))
   {
      _soundOutput->play(sound);
   }
}

void Editor::stopSounds()
{
   if (_soundOutput)
   {
      _soundOutput->stopAll();
   }
}

void Editor::registerSoundCommands()
{
   addCommand(
      "Mute or unmute the sounds of events",
      "",
      0,
      [this]
      {
         SoundSettings settings = _userSettings.sound;
         settings.isMuted = !settings.isMuted;
         setSoundSettings(settings);
         showStatus(settings.isMuted ? "Sounds are off" : "Sounds are on");
      },
      [this] { return canPlaySounds(); }
   );
}
