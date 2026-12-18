# Exporting

<img src="media/export.png" alt="Export: pixel art sheet" width="380"> <img src="media/export-smooth.png" alt="Export: game runtime" width="380">

Press **Export** (top right) or **Ctrl+E**. Pick a starting point at the top, tick what you need,
then **Export**. The settings are saved with the project.

| Start with | You get |
|---|---|
| **Pixel art sheet** | sprite sheet with the engine's and Aseprite / TexturePacker JSON, a GIF of each animation |
| **Game runtime** | Spine JSON and a packed texture atlas: any Spine runtime loads them as they are |
| **Video** | a smooth MP4 or WebM of each animation |
| **PNG frames** | smooth, full-size PNG frames of each animation, for video editors and engines |

- Pixel art is drawn from your large art with the project's palette, like the **Pixel preview**.
  A new character starts with **PNG frames**; ticking a pixel art format brings up the Pixel
  preview (or open it from **View > Pixel preview**).
- **Both directions** writes each animation facing right and mirrored left (`_r`, `_l`).
- **Every skin** writes each [skin](skins.md) into a folder of its name.
- Events and hitboxes of every frame go into the sheet JSON.
- Export runs next to the editor: keep working, or **Cancel** it.

Videos need [FFmpeg](https://ffmpeg.org). Without it they come out as animated PNGs.

## Command line

The same exports from build scripts, without opening the editor:

    kinetik_cli export <project> [--skin <name>] [--format <id>[,<id>...]] [animation ...]
    kinetik_cli frame <project> [--skin <name>] <animation> <frame> <sprite.png> [large.png]
    kinetik_cli mix <project> [--skin <name>] [mix ...]
    kinetik_cli retarget <from project> <to project> [animation ...]

- `export` writes what the project's export settings ask for, or the formats `--format` names:
  `engine`, `aseprite`, `gif`, `frames`, `large`, `spine`, `sequence`, `video`.
- `frame` renders one frame, sprite size and optionally large.
- `mix` saves the [mix preview's](mix-preview.md) mixes as GIFs, all of them or the ones named.
- `retarget` [copies animations](copy-animations.md) from one character to another.
- `--skin <name>` picks the skin; `--plugins <folder>` loads [plugins](plugins.md) first, for their
  formats.

`kinetik_cli` without arguments lists every format.
