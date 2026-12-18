# Kinetik

[![Build](https://github.com/varnholt/kinetik/actions/workflows/build.yml/badge.svg)](https://github.com/varnholt/kinetik/actions/workflows/build.yml)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-blue.svg)](LICENSE)

Bone animation for 2D characters, made for artists. Build a character from your drawing, pose it
by its hands and feet, and get pixel-art sprites, smooth frames, game files or videos out.

![Kinetik playing a run: the rig on the stage, keys in the timeline, the pixel-art sprite on the right](docs/media/editor.gif)

| | | |
|:-:|:-:|:-:|
| [<img src="docs/media/rig-mode.png" width="260" alt="Rig mode">](docs/your-character.md) | [<img src="docs/media/auto-rig.png" width="260" alt="Auto-rig">](docs/your-character.md) | [<img src="docs/media/motion-from-video.png" width="260" alt="Motion from video">](docs/motion-from-video.md) |
| **Your own character**: drop in the parts | **Auto-rig**: bones from one picture | **Motion from video**: film it, get keys |
| [<img src="docs/media/graph.png" width="260" alt="Curves">](docs/curves.md) | [<img src="docs/media/act-out.png" width="260" alt="Act it out">](docs/act-it-out.md) | [<img src="docs/media/copy-animations.png" width="260" alt="Copy animations">](docs/copy-animations.md) |
| **Curves**: ease, overshoot, hold | **Act it out**: drag while it plays | **Copy animations** to another character |
| [<img src="docs/media/meshes.png" width="260" alt="Meshes">](docs/meshes.md) | [<img src="docs/media/follow-through.png" width="260" alt="Follow-through">](docs/follow-through.md) | [<img src="docs/media/mix-preview.png" width="260" alt="Mix preview">](docs/mix-preview.md) |
| **Meshes**: parts that bend | **Follow-through**: hair and cloth sway | **Mix preview**: crossfades, layers |

## Get it

Download the zip for Windows, macOS or Linux from
[Releases](https://github.com/varnholt/kinetik/releases), unzip it and run `kinetik`.

To try it right away, open `examples/player/spine/player.kinetik.json`: a finished character
with 22 animations.

## What you need

A drawing of your character. Three ways in, all on the start screen:

- **New character**: drop in your part images (head, arms, legs) and connect them in Rig mode.
- **Start from a Photoshop or Aseprite file**: every layer becomes a part, already in place.
- **Auto-rig a character picture**: drop in one picture; Kinetik suggests the bones and cuts the parts.

No other tool needed. Kinetik saves characters as Spine JSON, so Spine runtimes can load them,
and it opens Spine JSON files too.

## What you get

![The jump: puppet and pixel-art sprite](docs/media/jump.gif)

- **Pixel art**: sprite sheets facing right and mirrored left, Aseprite / TexturePacker JSON,
  GIFs, single frames
- **Smooth art**: Spine JSON with a packed texture atlas, full-size PNG sequences, MP4 or WebM
  videos
- Events and hitboxes on every frame, for the game

## Start here

- [Your first animation](docs/first-animation.md): a jump in five steps
- [Your own character](docs/your-character.md): Rig mode, layered files, auto-rig
- [Editing keys in the timeline](docs/dopesheet.md)
- [Shaping motion with curves](docs/curves.md): ease, overshoot and hold between keys
- [Motion paths](docs/motion-paths.md): see and drag the arc of a hand or foot
- [Act it out](docs/act-it-out.md): drag bones while it plays, Kinetik records keys
- [Motion from video](docs/motion-from-video.md): film a move, get keys
- [Copy animations from another character](docs/copy-animations.md)
- [Mix preview](docs/mix-preview.md): crossfades and layered animations, as a game plays them
- [Skins](docs/skins.md): outfits and variants
- [Colour, draw order, events and hitboxes](docs/part-keys.md)
- [Meshes](docs/meshes.md): parts that bend
- [Paths](docs/paths.md): tails and ropes that follow a curve
- [Follow-through](docs/follow-through.md): hair and cloth that sway by themselves
- [Exporting](docs/exporting.md): pixel art, smooth frames, videos, command line
- [Live link](docs/live-link.md): see your edits in the running game
- [Plugins](docs/plugins.md): new formats, importers, panels and commands

## Command line

    kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]
    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
    kinetik_cli mix <project> [--skin <name>] [mix ...]
    kinetik_cli retarget <from project> <to project> [animation ...]

Export, save the mix preview's mixes as GIFs, or copy animations between characters from build
scripts, without opening the editor. `--plugins <folder>` loads plugins first. More in
[Exporting](docs/exporting.md#command-line).

## Build it yourself

Needs CMake 3.25+ and a C++23 compiler (Visual Studio 2022 or newer on Windows).

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    build/kinetik_tests

CMake downloads everything else.

Rig format, project file, pixel conversion and scripting details: [technical notes](docs/technical.md).

## Credits

- Character art in the examples: dstar, used with permission.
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
