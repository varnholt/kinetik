# <img src="resources/icon.png" alt="" width="48"> Kinetik

[![Build](https://github.com/varnholt/kinetik/actions/workflows/build.yml/badge.svg)](https://github.com/varnholt/kinetik/actions/workflows/build.yml)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-blue.svg)](LICENSE)

Bone animation for 2D characters, made for artists. Build a character from your drawing, pose it
by its hands and feet, and get smooth frames, game files, videos or pixel-art sprites out.

**Try it in your browser:** [varnholt.github.io/kinetik](https://varnholt.github.io/kinetik/), nothing to
install. Projects save as a zip download. Motion from video, the live camera, the live game link, MP4 and WebM
export and compiled add-ons need the desktop version.

[![Kinetik in 17 seconds: the dragon breathing fire, its second skin, the storm mage's spell, the ninja's moves, the mage's walk copied onto the ninja and the pixel-art sprite](docs/media/demo.gif)](docs/media/demo.mp4)

The clip is also a [sharper video](docs/media/demo.mp4). Every frame of it was exported from the examples with
`kinetik_cli`.

![The dragon mid-roar in the editor: bones, the spine path, foot IK and keys in the timeline](docs/media/dragon/editor-roar.png)

## What you can do

<table>
<tr><td width="60%"><a href="docs/your-character.md#rig-mode"><img src="docs/media/clips/ik.gif" alt="The ninja: hands and a foot dragged, the arms and the leg follow"></a></td><td><b><a href="docs/your-character.md#rig-mode">IK</a></b><br>Drag a hand or foot, the arm or leg follows.</td></tr>
<tr><td width="60%"><a href="docs/paths.md"><img src="docs/media/clips/paths.gif" alt="One path point dragged: the whole neck of the dragon follows"></a></td><td><b><a href="docs/paths.md">Paths</a></b><br>A neck, tail or rope follows a curve. Drag one point and the whole neck bends.</td></tr>
<tr><td width="60%"><a href="docs/meshes.md"><img src="docs/media/clips/meshes.gif" alt="The wing bone turned: the wing bends smoothly"></a></td><td><b><a href="docs/meshes.md">Meshes</a></b><br>Parts bend over several bones: the wing folds smoothly as its bone turns.</td></tr>
<tr><td width="60%"><a href="docs/follow-through.md"><img src="docs/media/clips/follow-through.gif" alt="The same wing gust without and with follow-through: with it, the spines and wing tips swing behind and settle"></a></td><td><b><a href="docs/follow-through.md">Follow-through</a></b><br>Spines, wing tips, hair and cloth swing behind the move and settle by themselves.</td></tr>
<tr><td width="60%"><a href="docs/skins.md"><img src="docs/media/clips/skins.gif" alt="The dragon's idle in the default skin, then in the phase2 skin with glowing cracks"></a></td><td><b><a href="docs/skins.md">Skins</a></b><br>One click swaps a whole set of parts: an outfit, a variant, a boss phase.</td></tr>
<tr><td width="60%"><a href="docs/part-keys.md#colour"><img src="docs/media/clips/blend-modes.gif" alt="The fire breath with the fire drawn normally (top) and with Add (bottom): Add brightens what is behind it"></a></td><td><b><a href="docs/part-keys.md#colour">Blend modes</a></b><br>Fire and glow brighten what is behind them.</td></tr>
<tr><td width="60%"><a href="docs/act-it-out.md"><img src="docs/media/clips/act-it-out.gif" alt="After the count-in, the hand is dragged while the walk plays; the next loop plays the recorded wave"></a></td><td><b><a href="docs/act-it-out.md">Act it out</a></b><br>Drag a hand while the animation plays. Kinetik records the move as keys.</td></tr>
<tr><td width="60%"><a href="docs/pixel-art.md"><img src="docs/media/clips/pixel-art.gif" alt="The walk and the throw as smooth frames and as the pixel-art sprite, scaled up 2 times"></a></td><td><b><a href="docs/pixel-art.md">Pixel art</a></b><br>The pixel preview shows the game sprite of every frame; export sprite sheets and GIFs.</td></tr>
<tr><td width="60%"><a href="docs/ai-agents.md"><img src="docs/media/clips/ai-agents.gif" alt="An AI agent makes a greeting through the live link: each call shows in the open editor at once"></a></td><td><b><a href="docs/ai-agents.md">AI agents</a></b><br>Claude Code and other agents build and animate with you. Their keys show in your open editor at once.</td></tr>
<tr><td width="60%"><a href="docs/copy-animations.md"><img src="docs/media/clips/copy-animations.gif" alt="The storm mage and the ninja walking side by side with the same walk"></a></td><td><b><a href="docs/copy-animations.md">Copy animations</a></b><br>Give the ninja the storm mage's walk in one step.</td></tr>
</table>

Also: [your own character and auto-rig](docs/your-character.md), [motion from video](docs/motion-from-video.md),
[curves](docs/curves.md) and the
[mix preview](docs/mix-preview.md).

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
- **Storm mage**: a manga-style hero with staff and cape: idle, walk, a spell and a hit reaction.
  More: [the storm mage](docs/storm-mage.md).
- **Ninja**: all in black with a red scarf, a good first character to try things on. Her hands and
  feet are ready to drag; she stands, walks, jumps and throws a star. Try
  [copying the storm mage's walk](docs/copy-animations.md) onto her.

## What you need

A drawing of your character. Three ways in, all on the start screen:

- **New character**: drop in your part images (head, arms, legs) and connect them in Rig mode.
- **Import layers from Photoshop or Aseprite**: every layer becomes a part, already in place.
- **Auto-rig a character picture**: drop in one picture; Kinetik suggests the bones and cuts the parts.

No other tool needed. Kinetik saves characters as Spine JSON, so Spine runtimes can load them,
and it opens Spine JSON files too. Spine binary skeletons (`.skel`) open and save as well.

## What you get

- **Smooth art**: Spine JSON with a packed texture atlas, full-size PNG sequences, MP4 or WebM
  videos
- **Web page**: one HTML file that plays the character in any browser ([more](docs/exporting.md#web-page))
- **Pixel art**: sprite sheets, Aseprite JSON and GIFs, drawn from your animation ([more](docs/pixel-art.md))
- Events and hitboxes on every frame, for the game

## Start here

In Kinetik, press **F1** or click the question mark: **Show me how** leads you through the first steps, one click at
a time, on your own character.

**Tutorials**

- [Your first animation](docs/first-animation.md): a jump in five steps
- [Rig a character step by step](docs/rig-a-character.md): from loose pictures to the first pose
- [Make your character walk](docs/walk.md): borrow a walk, or pose one in four poses

**Build a character**

- [Your own character](docs/your-character.md): Rig mode, layered files, auto-rig
- [Meshes](docs/meshes.md): parts that bend
- [Paths](docs/paths.md): tails and ropes that follow a curve
- [Follow-through](docs/follow-through.md): hair and cloth that sway by themselves
- [Skins](docs/skins.md): outfits and variants
- [Sliders](docs/sliders.md): a dial or a bone that plays a whole animation

**Animate**

- [Editing keys in the timeline](docs/dopesheet.md)
- [Shaping motion with curves](docs/curves.md): ease, overshoot and hold between keys
- [Motion paths](docs/motion-paths.md): see and drag the arc of a hand or foot
- [Act it out](docs/act-it-out.md): drag bones while it plays, Kinetik records keys
- [Motion from video](docs/motion-from-video.md): film a move, get keys
- [Live camera](docs/live-camera.md): the character copies you in front of the webcam, record it as keys
- [Copy animations from another character](docs/copy-animations.md)
- [Mix preview](docs/mix-preview.md): crossfades and layered animations, as a game plays them
- [Colour, draw order, events, sounds, hitboxes, masks and picture sequences](docs/part-keys.md)

**Use it in a game or a video**

- [Exporting](docs/exporting.md): smooth frames, game files, videos, command line
- [Pixel art](docs/pixel-art.md): sprites, palette, reference sheet, pixel exports
- [Live link](docs/live-link.md): see your edits in the running game

**Extend it**

- [Plugins](docs/plugins.md): new formats, importers, panels and commands
- [AI agents](docs/ai-agents.md): Claude Code and other agents build and animate with you

Dark or light: **View > Appearance** sets the theme (or follows the system), the text size and
the accent colour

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

### In the browser

Kinetik also runs as a web page (WebAssembly and WebGL 2). Every CI run of the `wasm` job
uploads it as the `browser-page` artifact. To try it locally, build it with
[Emscripten](https://emscripten.org) 6.0.1 and serve the folder with any web server:

    emcmake cmake -S . -B build-wasm -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build-wasm --target kinetik
    python -m http.server -d build-wasm 8000

Then open http://localhost:8000/kinetik.html in Chrome, Edge or Firefox. Opening asks the
browser's file picker for files; saving and exporting download them (a saved project comes as a
zip, which opens again). The page keeps your work in the browser's storage: changes are kept a
moment after you stop editing, and a reload or a later visit opens the project again. **File >
Forget the work kept in this browser** clears it. Motion from video, the live link, video export
and compiled add-ons need the desktop version.

To publish the page on GitHub Pages: in the repository settings set **Pages > Source** to
**GitHub Actions**, and add the repository variable `PUBLISH_BROWSER_PAGE` with the value
`true`. The `pages` job then publishes the page of every push to `main`.

Rig format, project file, pixel conversion and scripting details: [technical notes](docs/technical.md).

## Credits

- The example characters (dragon, storm mage, ninja) were made
  for Kinetik and is MIT licensed like the rest. The dragon's parts were drawn by scripts and
  painted over with the Stable Diffusion XL base model, all run locally.
- Built with [Dear ImGui](https://github.com/ocornut/imgui), [GLFW](https://www.glfw.org/),
  [nlohmann/json](https://github.com/nlohmann/json), [stb](https://github.com/nothings/stb),
  [gif-h](https://github.com/charlietangora/gif-h), [tinyik](https://github.com/varnholt/tinyik),
  [Lua](https://www.lua.org/) and, for the file dialogs on macOS and Linux,
  [portable-file-dialogs](https://github.com/samhocevar/portable-file-dialogs).
- The sounds of events: [miniaudio](https://miniaud.io/) (public domain or MIT-0) and stb_vorbis, part of stb.
- Motion from video: [RTMPose](https://github.com/open-mmlab/mmpose/tree/main/projects/rtmpose)
  by OpenMMLab (Apache 2.0), run by [ONNX Runtime](https://onnxruntime.ai/) (MIT).
- The Windows and Linux downloads include [FFmpeg](https://ffmpeg.org/) 9.1 (LGPL v2.1 or later),
  a build by [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds), to read and write videos.
  Its notice and source links are in `ffmpeg/FFMPEG-LICENSE.txt`.
- Fonts: [Inter](https://rsms.me/inter/), [Font Awesome Free](https://fontawesome.com/) and, for
  Japanese file names, a subset of [Noto Sans JP](https://github.com/notofonts/noto-cjk)
  (`resources/fonts`), all under the SIL Open Font License 1.1; icon names from
  [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) (zlib). The icon font, the icon
  names and portable-file-dialogs are kept in `external/` with their licence texts.

## Licence

[MIT](LICENSE)
