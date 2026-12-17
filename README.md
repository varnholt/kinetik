# Kinetik

[![Build](https://github.com/varnholt/kinetik/actions/workflows/build.yml/badge.svg)](https://github.com/varnholt/kinetik/actions/workflows/build.yml)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-blue.svg)](LICENSE)

Pose a big cutout character, get pixel-art animations out.

![The jump: puppet and sprite](docs/media/jump.gif)

You move a large puppet by its hands and feet. Kinetik turns every frame into a clean
pixel-art sprite, live, while you pose.

![Kinetik](docs/media/editor.png)

## Get it

Download the zip for Windows, macOS or Linux from
[Releases](https://github.com/varnholt/kinetik/releases), unzip it and run `kinetik`.

To try it right away, open `examples/player/spine/player.kinetik.json`: a finished character
with 22 animations.

## Start here

👉 **[Your first animation](docs/first-animation.md)**: a jump in five steps.

👉 **[Shaping motion with curves](docs/curves.md)**: ease, overshoot and hold between keys.

👉 **[Mix preview](docs/mix-preview.md)**: crossfades and layered animations, as a game plays them.

## What you need

A rigged character: a [Spine](http://esotericsoftware.com/) JSON skeleton and its part images.
The example in `examples/player` shows how one looks.
Open the skeleton with **File > Open**. Kinetik keeps its own settings in a
`<name>.kinetik.json` file next to it.

## What you get

- Sprite sheets, facing right and mirrored left
- Aseprite / TexturePacker JSON
- GIFs of every animation
- Single frames as PNG, sprite size or large

## Command line

    kinetik_cli export <project> [animation ...]
    kinetik_cli frame <project> <animation> <frame> <sprite.png> [large.png]

Export from build scripts, without opening the editor.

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
  [gif-h](https://github.com/charlietangora/gif-h) and [tinyik](https://github.com/varnholt/tinyik).
- Fonts: [Inter](https://rsms.me/inter/) and [Font Awesome Free](https://fontawesome.com/)
  (SIL Open Font License 1.1), icon names from
  [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) (zlib).

## Licence

[MIT](LICENSE)
