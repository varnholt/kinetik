// Tests for the sounds of events: reading the files, what plays when, mixing, saving with the
// character, and the sound of exported videos. No test opens the loudspeakers.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/project.h"
#include "core/sound.h"
#include "exporters/export_all.h"
#include "exporters/video_export.h"
#include "io/file_bytes.h"
#include "io/program_pipe.h"
#include "io/sound_file.h"

#ifdef KINETIK_HAS_EDITOR
#include "editor/editor.h"
#endif

namespace
{
constexpr double frameMilliseconds = 100.0;
constexpr double tolerance = 1e-3;

SoundClip steadyClip(double seconds, float level)
{
   SoundClip clip;
   clip.samples.assign(static_cast<size_t>(seconds * soundSampleRate) * soundChannels, level);
   return clip;
}

bool isNear(double a, double b)
{
   return std::abs(a - b) < tolerance;
}

// A tone, as encoders expect it: some filter a steady level out.
SoundClip toneClip(double seconds)
{
   constexpr double radiansPerSample = 440.0 * 2.0 * 3.14159265 / soundSampleRate;
   SoundClip clip = steadyClip(seconds, 0.0f);
   for (size_t i = 0; i < clip.samples.size(); ++i)
   {
      clip.samples[i] = static_cast<float>(0.6 * std::sin(static_cast<double>(i / soundChannels) * radiansPerSample));
   }
   return clip;
}

// How loud a track is around a moment: the peak of that hundredth of a second.
float peakAt(const SoundClip& track, double seconds)
{
   const std::vector<float> peaks = soundPeaks(track);
   const auto index = static_cast<size_t>(seconds * soundPeaksPerSecond);
   return (index < peaks.size()) ? peaks[index] : 0.0f;
}

// The left level of a track at a moment.
float leftAt(const SoundClip& track, double seconds)
{
   return track.samples[static_cast<size_t>(seconds * soundSampleRate) * soundChannels];
}

void testSoundFiles(const Check& check)
{
   const SoundClip clip = steadyClip(0.1, 0.5f);
   const auto read = decodeSound(wavFile(clip));
   check(read && (read->length() == clip.length()) && isNear(leftAt(*read, 0.05), 0.5), "a WAV file reads back as it was written");
   for (const char* file : {"blip.ogg", "blip.mp3"})
   {
      const auto bytes = readFileBytes(std::filesystem::path(TEST_DATA_FOLDER) / "sounds" / file);
      const auto sound = decodeSound(bytes.value());
      check(sound && (sound->seconds() > 0.15) && (sound->seconds() < 0.35), std::string(file) + " is read at its length");
      check(sound && (std::ranges::max(sound->samples) > 0.1f), std::string(file) + " is not silent");
   }
   const std::vector<uint8_t> noSound{'n', 'o', ' ', 's', 'o', 'u', 'n', 'd'};
   check(!decodeSound(noSound) && !decodeSound({}), "a file that is no sound is refused");
   const std::vector<float> peaks = soundPeaks(clip);
   check((peaks.size() == 10) && std::ranges::all_of(peaks, [](float p) { return isNear(p, 0.5); }), "peaks show how loud a sound is");
}

void testSoundMixing(const Check& check)
{
   const SoundClip clip = steadyClip(0.1, 0.5f);
   const SoundClip track = mixSounds({{0, &clip, 1, 0}, {0.05, &clip, 0.5, 0}, {0.25, &clip, 1, 1}}, 0.3);
   check(isNear(track.seconds(), 0.3), "a track is as long as asked, longer sounds are cut");
   check(isNear(leftAt(track, 0.02), 0.5) && isNear(leftAt(track, 0.07), 0.75), "sounds that overlap add up, each at its volume");
   check(isNear(leftAt(track, 0.2), 0), "between sounds it is silent");
   const size_t late = static_cast<size_t>(0.27 * soundSampleRate) * soundChannels;
   check(isNear(track.samples[late], 0) && isNear(track.samples[late + 1], 0.5), "balance 1 plays on the right only");
   const SoundClip loud = mixSounds({{0, &clip, 1, 0}, {0, &clip, 1, 0}, {0, &clip, 1, 0}}, 0.1);
   check(isNear(leftAt(loud, 0.05), 1), "too many sounds at once stay within the loudest level");
}

void testSoundTiming(const Check& check)
{
   const SoundClip clip = steadyClip(0.1, 0.5f);
   Rig rig;
   rig.events.push_back({"step", {}, "step.wav"});
   rig.events.push_back({"hit", {}, ""});
   Animation animation;
   animation.frameCount = 4;
   animation.frameMilliseconds = frameMilliseconds;
   EventValue quiet;
   quiet.volume = 0.25;
   setKey(animation.events[0], 1, quiet);
   setKey(animation.events[0], 3, EventValue{});
   setKey(animation.events[1], 2, EventValue{});
   const auto lookup = [&clip](const std::string&) { return &clip; };
   const auto looped = soundsOfPlayback(rig, animation, {0, 1, 2, 3, 0, 1, 2, 3}, frameMilliseconds, lookup);
   check((looped.size() == 4) && isNear(looped[0].seconds, 0.1) && isNear(looped[2].seconds, 0.5), "a loop plays its sounds each round");
   check(!looped.empty() && isNear(looped[0].volume, 0.25), "a key sets the volume of its sound");
   const auto held = soundsOfPlayback(rig, animation, {0, 1, 2, 3, 3, 3}, frameMilliseconds, lookup);
   check(held.size() == 2, "a held last frame plays its sound once");
}

Project projectWithSound(const std::filesystem::path& folder, const std::string& fileName)
{
   Project project = Project::open(EXAMPLE_PROJECT_FILE).value();
   project.moveTo(folder / "hero.kinetik.json", "hero.json");
   const std::string name = project.addSound(fileName, wavFile(toneClip(0.2))).value();
   project.spine.rig.events.push_back({"beep", {}, name});
   const int event = project.spine.rig.findEvent("beep");
   setKey(project.spine.animations.front().events[event], 1, EventValue{});
   return project;
}

void testSoundsAreSaved(const Check& check, const std::filesystem::path& folder)
{
   Project project = projectWithSound(folder / "first", "step.wav");
   check(project.save() && std::filesystem::exists(folder / "first/hero_sounds/step.wav"), "saving puts the sound into the sounds folder");
   auto opened = Project::open(folder / "first/hero.kinetik.json");
   check(opened && (opened->soundClip("step.wav") != nullptr), "the sound is there when the character opens again");
   check(opened->addSound("step.wav", wavFile(steadyClip(0.3, 0.1f))) == "step_2.wav", "another sound of that name gets its own");
   opened->moveTo(folder / "second/other.kinetik.json", "other.json");
   check(opened->save() && std::filesystem::exists(folder / "second/other_sounds/step.wav"), "Save As takes the sounds along");
   check(!std::filesystem::exists(folder / "second/other_sounds/step_2.wav"), "a sound no event uses is not written");
   const auto moved = Project::open(folder / "second/other.kinetik.json");
   check(moved && (moved->soundClip("step.wav") != nullptr), "the copy finds its sounds");

   Project target = Project::open(EXAMPLE_PROJECT_FILE).value();
   target.addSound("step.wav", wavFile(steadyClip(0.1, 0.9f))).value();
   std::vector<EventData> events{{"beep", {}, "step.wav"}};
   target.adoptSounds(project, events);
   check((events.front().audio == "step_2.wav") && (target.soundClip("step_2.wav") != nullptr), "copied animations bring their sounds");
}

#ifndef __EMSCRIPTEN__
void testVideoSound(const Check& check, const std::filesystem::path& folder)
{
   Project project = projectWithSound(folder / "video", "step.wav");
   project.settings.exports = {};
   project.settings.exports.engineSpriteset = project.settings.exports.asepriteSheet = project.settings.exports.gifs = false;
   project.settings.exports.videos = true;
   project.settings.exports.spineRuntime = true;
   project.settings.exports.folder = "out";
   const Animation& animation = project.spine.animations.front();
   const std::filesystem::path out = folder / "video/out";
   if (!isFfmpegInstalled())
   {
      return;
   }
   for (const char* kind : {"mp4", "webm"})
   {
      project.settings.exports.videoFormat = kind;
      const ExportReport report = exportAnimations(project, {&animation}, {defaultSkin});
      const auto video = out / "video" / (animation.name + "." + kind);
      check(report.errors.empty() && std::filesystem::exists(video), std::string(kind) + " with sound is written");
      const auto heard = folder / (std::string(kind) + ".wav");
      closePipe(openPipe(
         programCommand("ffmpeg") + commandText(" -v error -nostdin -y -i ") + quoted(video) + commandText(" -vn ") + quoted(heard) +
            discardOutput(),
         PipeDirection::Read
      ));
      const auto bytes = readFileBytes(heard);
      const auto track = decodeSound(bytes.value_or(std::vector<uint8_t>{}));
      const double start = animation.frameMilliseconds / millisecondsPerSecond;
      check(track && (peakAt(*track, start + 0.1) > 0.3f), std::string(kind) + " plays the sound of the event on its frame");
      check(track && (peakAt(*track, start + 0.3) < 0.1f), std::string(kind) + " is silent after the sound");
      check(!std::filesystem::exists(out / "video" / (animation.name + ".sound.wav")), "no sound file is left next to the video");
   }
   check(std::filesystem::exists(out / "hero_sounds/step.wav"), "the game gets the sound next to its skeleton");
}
#endif

#ifdef KINETIK_HAS_EDITOR
// Counts what the editor plays instead of playing it.
class CountingOutput : public SoundOutput
{
public:
   explicit CountingOutput(int& played) : _played(played)
   {
   }
   void play(const SoundStart&) override
   {
      ++_played;
   }
   void stopAll() override
   {
   }
   void setVolume(float) override
   {
   }

private:
   int& _played;
};

void testEditorSounds(const Check& check, const std::filesystem::path& folder)
{
   const auto file = folder / "click.wav";
   writeFileBytes(file, wavFile(steadyClip(0.1, 0.5f)));
   Editor editor(folder);
   editor.openProject(EXAMPLE_PROJECT_FILE);
   int played = 0;
   editor.setSoundOutput(std::make_unique<CountingOutput>(played));
   editor.setEvent(2, "click", {});
   editor.setEventSound("click", editor.takeInSound(file).value());
   editor.setFrame(1);
   check(played == 0, "a frame without an event is silent");
   editor.setFrame(2);
   check(played == 1, "moving onto the event plays its sound");
   SoundSettings muted;
   muted.isMuted = true;
   editor.setSoundSettings(muted);
   editor.setFrame(1);
   editor.setFrame(2);
   check(played == 1, "muted, nothing plays");
   check(Editor(folder).userSettings().sound.isMuted, "the editor remembers that it is muted");
   editor.undo();
   check(editor.rig().events[static_cast<size_t>(editor.rig().findEvent("click"))].audio.empty(), "undo takes the sound away again");
   check(!editor.takeInSound(EXAMPLE_PROJECT_FILE), "a file that is no sound is not taken in");
}
#endif
}  // namespace

void testSounds(const Check& check)
{
   testSoundFiles(check);
   testSoundMixing(check);
   testSoundTiming(check);
   const auto folder = emptyTestFolder("sounds");
   testSoundsAreSaved(check, folder);
#ifndef __EMSCRIPTEN__
   testVideoSound(check, folder);
#endif
#ifdef KINETIK_HAS_EDITOR
   testEditorSounds(check, folder);
#endif
}
