# <img src="resources/icon.png" alt="" width="48"> Kinetik

[![Build](https://github.com/varnholt/kinetik/actions/workflows/build.yml/badge.svg)](https://github.com/varnholt/kinetik/actions/workflows/build.yml)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-blue.svg)](LICENSE)

Bone animation for 2D characters, made for artists. Build a character from your drawing, pose it
by its hands and feet, and get smooth frames, game files, videos or pixel-art sprites out.

![The dragon example breathing fire: one character, 9 animations, made in Kinetik](docs/media/dragon/hero.gif)

![The dragon mid-roar in the editor: bones, the spine path, foot IK, hit boxes and keys in the timeline](docs/media/dragon/editor-roar.png)

<table>
<tr><td align="center" width="33%"><a href="docs/your-character.md"><img src="docs/media/thumbs/rig-mode.png" alt="Your own character"></a><br><b>Your own character</b>: drop in the parts</td><td align="center" width="33%"><a href="docs/your-character.md"><img src="docs/media/thumbs/auto-rig.png" alt="Auto-rig"></a><br><b>Auto-rig</b>: bones from one picture</td><td align="center" width="33%"><a href="docs/motion-from-video.md"><img src="docs/media/thumbs/motion-from-video.png" alt="Motion from video"></a><br><b>Motion from video</b>: film it, get keys</td></tr>
<tr><td align="center" width="33%"><a href="docs/curves.md"><img src="docs/media/thumbs/graph.png" alt="Curves"></a><br><b>Curves</b>: ease, overshoot, hold</td><td align="center" width="33%"><a href="docs/act-it-out.md"><img src="docs/media/thumbs/act-out.png" alt="Act it out"></a><br><b>Act it out</b>: drag while it plays</td><td align="center" width="33%"><a href="docs/copy-animations.md"><img src="docs/media/thumbs/copy-animations.png" alt="Copy animations"></a><br><b>Copy animations</b>: to another character</td></tr>
<tr><td align="center" width="33%"><a href="docs/meshes.md"><img src="docs/media/thumbs/meshes.png" alt="Meshes"></a><br><b>Meshes</b>: parts that bend</td><td align="center" width="33%"><a href="docs/follow-through.md"><img src="docs/media/thumbs/follow-through.png" alt="Follow-through"></a><br><b>Follow-through</b>: hair and cloth sway</td><td align="center" width="33%"><a href="docs/mix-preview.md"><img src="docs/media/thumbs/mix-preview.png" alt="Mix preview"></a><br><b>Mix preview</b>: crossfades and layers</td></tr>
</table>

## Get it

Download the zip for Windows, macOS or Linux from
[Releases](https://github.com/varnholt/kinetik/releases), unzip it and run `kinetik`.

To try it right away, click an example on the start screen (or **File > Open example**): a
finished character, rigged and animated. It opens as a copy: the first save asks where to keep
yours, and the example stays as it is.

- **Boss**: a fire-breathing dragon, an end boss with 9 animations
  (idle, roar, bite, fire breath, wing gust, tail sweep, hurt, phase change, death). Its spine,
  neck and tail follow one path, four legs stand on IK, the wings are bending meshes, fire and
  glow use the Add blend mode, a second skin cracks it open with molten light, and hit boxes and
  events mark every attack. More: [the dragon](docs/dragon.md).
- **Player**: dstar's pixel-art hero with 22 animations.

## What you need

A drawing of your character. Three ways in, all on the start screen:

- **New character**: drop in your part images (head, arms, legs) and connect them in Rig mode.
- **Start from a Photoshop or Aseprite file**: every layer becomes a part, already in place.
- **Auto-rig a character picture**: drop in one picture; Kinetik suggests the bones and cuts the parts.

No other tool needed. Kinetik saves characters as Spine JSON, so Spine runtimes can load them,
and it opens Spine JSON files too.

## What you get

- **Smooth art**: Spine JSON with a packed texture atlas, full-size PNG sequences, MP4 or WebM
  videos
- **Pixel art**: sprite sheets, Aseprite JSON and GIFs, drawn from your animation ([more](docs/pixel-art.md))
- Events and hitboxes on every frame, for the game

## Start here

- [Your first animation](docs/first-animation.md): a jump in five steps
- [Your own character](docs/your-character.md): Rig mode, layered files, auto-rig
- [Editing keys in the timeline](docs/dopesheet.md)
- [Shaping motion with curves](docs/curves.md): ease, overshoot and hold between keys
- [Motion paths](docs/motion-paths.md): see and drag the arc of a hand or foot
- [Act it out](docs/act-it-out.md): drag bones while it plays, Kinetik records keys
- [Motion from video](docs/motion-from-video.md): film a move, get keys
- [Live camera](docs/live-camera.md): the character copies you in front of the webcam, record it as keys
- [Copy animations from another character](docs/copy-animations.md)
- [Mix preview](docs/mix-preview.md): crossfades and layered animations, as a game plays them
- [Skins](docs/skins.md): outfits and variants
- [Colour, draw order, events and hitboxes](docs/part-keys.md)
- [Meshes](docs/meshes.md): parts that bend
- [Paths](docs/paths.md): tails and ropes that follow a curve
- [Follow-through](docs/follow-through.md): hair and cloth that sway by themselves
- [Exporting](docs/exporting.md): smooth frames, game files, videos, command line
- [Pixel art](docs/pixel-art.md): sprites, palette, reference sheet, pixel exports
- [Live link](docs/live-link.md): see your edits in the running game
- [Plugins](docs/plugins.md): new formats, importers, panels and commands
- [AI agents](docs/ai-agents.md): Claude Code and other agents build and animate with you

## Command line

    kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]
    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
    kinetik_cli mix <project> [--skin <name>] [mix ...]
    kinetik_cli retarget <from project> <to project> [animation ...]

Export, save the mix preview's mixes as GIFs, or copy animations between characters from build
scripts, without opening the editor. `--plugins <folder>` loads plugins first. More in
[Exporting](docs/exporting.md#command-line).

`kinetik_mcp` lets AI agents work with Kinetik over the Model Context Protocol:
[AI agents](docs/ai-agents.md).

## Build it yourself

Needs CMake 3.25+ and a C++23 compiler (Visual Studio 2022 or newer on Windows).

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    build/kinetik_tests

CMake downloads everything else.

Rig format, project file, pixel conversion and scripting details: [technical notes](docs/technical.md).

## Credits

- Character art of the player example: dstar, used with permission. The dragon example was made
  for Kinetik and is MIT licensed like the rest. The dragon's parts were drawn by scripts and
  painted over with the Stable Diffusion XL base model, all run locally.
- Built with [Dear ImGui](https://github.com/ocornut/imgui), [GLFW](https://www.glfw.org/),
  [nlohmann/json](https://github.com/nlohmann/json), [stb](https://github.com/nothings/stb),
  [gif-h](https://github.com/charlietangora/gif-h), [tinyik](https://github.com/varnholt/tinyik)
  and [Lua](https://www.lua.org/).
- Motion from video: [RTMPose](https://github.com/open-mmlab/mmpose/tree/main/projects/rtmpose)
  by OpenMMLab (Apache 2.0), run by [ONNX Runtime](https://onnxruntime.ai/) (MIT).
- Fonts: [Inter](https://rsms.me/inter/) and [Font Awesome Free](https://fontawesome.com/)
  (SIL Open Font License 1.1), icon names from
  [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) (zlib).

## Licence

[MIT](LICENSE)
