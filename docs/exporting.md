# Exporting

<img src="media/export-smooth.png" alt="Export: game runtime" width="380">

Press **Export** (top right) or **Ctrl+E**. Pick a starting point at the top, tick what you need,
then **Export**. The settings are saved with the project.

| Start with | You get |
|---|---|
| **Game runtime** | Spine JSON and a packed texture atlas: any Spine runtime loads them as they are |
| **Video** | a smooth MP4 or WebM of each animation |
| **PNG frames** | smooth, full-size PNG frames of each animation, for video editors and engines |
| **Web page** | one HTML file that plays the character in any browser ([more](#web-page)) |
| **Pixel art sheet** | sprite sheets, Aseprite JSON and GIFs: see [Pixel art](pixel-art.md) |

- A new character starts with **PNG frames**.
- **Game runtime** asks for the **Spine version** of your game's runtime: 4.3, 4.2
  or 4.1. A runtime loads no other version, so pick the one your game has. Physics needs 4.2 or
  newer. What only 4.3 can do is left out for an older version, and the export says so. Spine 4.2 and 4.3 games skip a two-bone IK when one of its bones does not inherit everything
  (Properties > Inherits); the export notes each one.
- **Game runtime** files are checked against the official Spine runtime (spine-cpp 4.1, 4.2 and 4.3):
  every frame of the example characters poses the same in a game as in Kinetik. One known exception:
  a two-bone IK limb whose upper bone is squashed unevenly bends slightly differently
  ([#157](https://github.com/varnholt/kinetik/issues/157)).
- **Animations** lists every animation with a checkbox. Untick the ones you do not need, to export
  one changed animation without rewriting the others. All are ticked at first.
- **Both directions in sprite sheets** writes each animation facing right and mirrored left (`_r`, `_l`)
  into the pixel art sprite sheets. **Merge repeated pixel art frames** writes frames that look the
  same once, with a longer duration. Both sit under **Pixel art**: smooth formats (Spine, PNG frames,
  video) face one way and keep every frame.
- **Every skin** writes each [skin](skins.md) into a folder of its name.
- Export runs next to the editor: keep working, or **Cancel** it.

Videos need [FFmpeg](https://ffmpeg.org). The Windows and Linux downloads include it; on macOS, install it. Without it videos come out as animated PNGs.

MP4 and WebM videos contain the [sounds of events](part-keys.md#sounds).

Each video plays its animation once. To get a longer clip, such as 10 seconds of a walk cycle, set
**Video length** below the formats: the animation loops until the video is that long, rounded up
to a whole frame. An animation longer than the length still plays once in full. An
animation set to play once (a jump, a death) holds its last frame for the rest of the time. At the
far left the slider reads **Play once**.

![Six PNG frames of the dragon's bite, as the export writes them](media/export-frames.png)

## Web page

**Web page** writes `<name>.html`: one file that plays the character in any browser. Open it with a
double click, send it to someone, or upload it to your web site or to itch.io. It needs no server and
loads nothing from the internet.

- Buttons pick the animation and the skin. The slider moves through the animation; **1x** changes the
  speed, and the last button switches between a light and a dark background.
- Drag to move the character, zoom with the mouse wheel or two fingers. **Fit** shows all of it again.
- The page holds the ticked animations and every skin. It opens with the skin you exported.
- A play-once animation starts over after a short rest on its last frame.

Every frame is the one Kinetik draws, with IK, meshes, masks and sway; between two frames the page
moves the parts smoothly. The examples give pages of about 1 MB (ninja), 4 MB (storm mage) and 8 MB
(dragon, two skins). Most of that is the pictures, so smaller part images make a smaller page.

Words after a `#` in the address choose what it shows, for example in a page of your own:

    <iframe src="ninja.html#animation=walk&controls=0&background=203040"></iframe>

| Option | Meaning |
|---|---|
| `animation=walk` | the animation it starts with |
| `skin=phase2` | the skin it starts with |
| `frame=12` | stops on this frame |
| `speed=0.5` | playing speed |
| `background=dark` | `dark`, `light` or a colour such as `203040` |
| `controls=0` | the character only, without the buttons |

## Command line

The same exports from build scripts, without opening the editor:

    kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]
    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
    kinetik_cli mix <project> [--skin <name>] [mix ...]
    kinetik_cli retarget <from project> <to project> [animation ...]

- `export` writes what the project's export settings ask for, or the formats `--format` names:
  `engine`, `aseprite`, `gif`, `frames`, `large`, `spine`, `sequence`, `video`, `web`.
- `frame` renders one frame, sprite size and optionally large.
- `mix` saves the [mix preview's](mix-preview.md) mixes as GIFs, all of them or the ones named.
- `retarget` [copies animations](copy-animations.md) from one character to another.
- `--skin <name>` picks the skin; `--plugins <folder>` loads [plugins](plugins.md) first, for their
  formats.

`kinetik_cli` without arguments lists every format.
