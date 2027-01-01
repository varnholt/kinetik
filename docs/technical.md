# Technical notes

For people building rigs, scripting exports or working on Kinetik itself.

## Rig

Spine 4.x JSON, read and written:

- bones (with shear and all transform modes), slots, skins, events
- region attachments, meshes with weights, linked meshes, paths, bounding boxes (hitboxes),
  clipping masks, sequences (pictures playing numbered images)
- IK (bend, mix, softness, stretch, compress, uniform), transform constraints (world and local,
  absolute and relative, offsets and mixes), path constraints, physics constraints
  (Spine 4.2)
- timelines: rotate, translate, scale (x and y with their own curves) and shear, attachment, colour
  (`rgba`, or `rgb` and `alpha`), draw order, deform, sequence, IK, transform, path, physics, events; stepped and bezier
  curves

Files of Spine 4.3 are read and written in their own layout (one list of constraints). Kinetik plays
their transform constraints with mapped properties and limits and keeps them as they are; only the mixes change in the
editor. The draw order keys of a folder become keys of the whole order. Sliders play as in Spine. A mask that Spine 4.3 turned
inside out or made convex is kept, but drawn as a plain mask.

Anything else in the file is kept on save. A new character is written as `<name>.json` with its
images in `<name>_images` next to it.

Spine binary skeletons (`.skel`) of Spine 4.2 are read and written too: Kinetik turns them into
the same JSON document and back, so they hold everything above. Binary files of other Spine
versions are refused with a message (export JSON for 4.3), because each version lays the file out differently. A mesh
whose triangles do not cover all its points can only be kept as JSON: the binary format has no
room for it.

## Project file

`<name>.kinetik.json` next to the skeleton (older `<name>.puppet.json` files still open). It holds:

- pixel scale (large-art pixels per sprite pixel), palette, default sprite cell and origin
- per animation: frame count, frame time, playback (loop, ping-pong, once), drawn facing, own cell
- export options (formats, atlas, video format, skins), the pose library, an optional reference
  sprite sheet to compare against
- the mix preview's saved mixes, the skin on screen, and the layered file the parts came from

## Pixel conversion

For artists: [Pixel art](pixel-art.md). Each sprite pixel takes the most common palette colour of its block of large-art pixels. Then a
fresh 1 px outline is drawn around the figure, plus inner lines where the large art draws lines.

## Exports

One `Exporter` per format (see [CONTRIBUTING](../CONTRIBUTING.md#extending-kinetik)); the
`kinetik_cli --format` id is in brackets.

- Sprite sheet PNG with an `animations.json` list (frames, offsets, origin, durations), `_r` and
  mirrored `_l` (`engine`)
- Aseprite "JSON hash" sheet data for TexturePacker, Phaser and Godot importers (`aseprite`)
- A GIF per animation (`gif`); PNG frames, sprite size (`frames`) and large art (`large`)
- Spine JSON with a packed texture atlas (`.atlas` and its pages) for the Spine runtimes (`spine`)
- Full-size, anti-aliased PNG sequences (`sequence`)
- A web page (`web`): one HTML file with the texture pages, every frame's points, colours, masks and
  draw order, and a small WebGL 2 player of its own (`resources/web_player.html`; the data is described
  in `src/exporters/web_page_data.h`)
- Videos (`video`): MP4 or WebM through FFmpeg when it is installed, animated PNG otherwise

Events and hitboxes go into each frame of the sheet JSON: `events` (name and optional value) and
`hitboxes` (name and points in sprite pixels, x right, y down, from the frame's top-left corner).

## Motion from video

Pose tracking runs RTMPose-m (OpenMMLab, Halpe 26 keypoints) with ONNX Runtime; fingers come
from a second RTMPose-m model (hand5, 21 keypoints) run on a square beyond each wrist, only when
the character has hand or finger bones. CMake downloads the runtime and both models
(`KINETIK_POSE_TRACKING`, on by default). Windows reads videos with Media Foundation, macOS with
AVFoundation. Linux, and kinds the system cannot read, use the `ffmpeg` and `ffprobe` programs:
the copy in the `ffmpeg/bin` folder next to the Kinetik executable first (the Windows and Linux
downloads include one, built by `tools/fetch_ffmpeg.py`), else the one on the PATH.

The live camera uses Media Foundation on Windows, AVFoundation on macOS and Video4Linux2
on Linux. Linux prefers YUYV and falls back to JPEG frames. Tracking runs on a separate
thread at 640 pixels and takes the newest available picture to avoid building up a delay.

## Live link and plugins

- Live link protocol and clients: [link/PROTOCOL.md](../link/PROTOCOL.md)
- Plugin interface for Lua scripts and compiled add-ons: [plugins/README.md](../plugins/README.md)
- AI agents through `kinetik_mcp`: [ai-agents.md](ai-agents.md)

## Screenshots without a person at the screen

The editor can save its window and quit, to check the look from scripts. The editor pictures in
these docs are made this way, from the examples.

| Variable | Meaning |
|---|---|
| `KINETIK_SNAPSHOT=<file.png>` | save the window after a few frames and quit |
| `KINETIK_SNAPSHOT_SIZE=<w>x<h>` | window size in pixels |
| `KINETIK_SNAPSHOT_STATE=<steps>` | comma-separated steps, see below |
| `KINETIK_SNAPSHOT_FRAMES=<folder>` | also save every frame there (`frame_0000.png`, ...), with the mouse cursor drawn: a recording |
| `KINETIK_UI_SCALE=<factor>` | display scale instead of the monitor's |

Steps, applied in order before the first frame:

| Step | Does |
|---|---|
| `animation=<name>`, `frame=<n>`, `bone=<name>` | pick an animation, frame and bone |
| `skin=<name>` | show a skin |
| `reference=<name>` | compare with this animation of the reference sheet |
| `palette=<query>` | open the command palette with a search |
| `command=<name>` | run a command by its name, as in the command palette (names with commas cannot be used) |
| `export`, `newcycle`, `graph` | open the export dialog, the new animation dialog, the Graph |
| `guides`, `guide=<id>` | open the list of guides, start one (`first_animation`, `rig`, `joint`, `walk`, `sway`, `export`) |
| `motion=<video>` | open motion from video with a video |
| `copyfrom=<project>` | open copy animations with another character |
| `preview=<a>><b>;<c>@<seconds>` | mix preview: tracks split by `;`, animations played in turn by `>`, shown at a time |
| `newcharacter` | start an empty character |
| `autorig=<picture>` | open Auto-rig with a picture (empty: the parts of the character) |
| `rig` | switch Rig mode on or off |
| `parts=<png or folder>;<...>` | add parts in the middle of the stage |
| `part=<name>` | pick a part in Rig mode |
| `bonetool`, `pathtool`, `meshtool`, `weighttool` | pick a Rig mode tool |

Then the mouse, one step every few frames: `hover=<x>:<y>`, `click=<x>:<y>`, `rclick=<x>:<y>`,
and `press=<x>:<y>` ... `release=<x>:<y>` for a drag. A hover glides to its point, so a drag
through several hovers is smooth. `wait=<frames>` waits before the mouse steps, e.g. for
tracking a video.

A recording runs at 60 frames a second of editor time, however long a frame takes to draw, so
playback, the count-in and previews keep their real speed in it. Turn the frames into a video or
GIF with any tool, e.g. `ffmpeg -framerate 60 -i frame_%04d.png clip.gif`. After the snapshot, `save` saves the project and
`saveas=<file.json>` saves the character as a new file.

The panel layout is never saved in snapshot runs.
