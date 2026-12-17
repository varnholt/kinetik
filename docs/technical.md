# Technical notes

For people building rigs, scripting exports or working on Kinetik itself.

## Rig

Spine 4.x JSON: bones, slots, region attachments, IK (bend, mix, softness, stretch, compress, uniform), rotate/translate/scale, attachment and IK
timelines, stepped and bezier curves. Anything else in the file is kept on save.

## Project file

`<name>.kinetik.json` next to the skeleton (older `<name>.puppet.json` files still open). It holds:

- pixel scale (large-art pixels per sprite pixel), palette, default sprite cell and origin
- per animation: frame count, frame time, playback (loop, ping-pong, once), drawn facing, own cell
- export options, the pose library, an optional reference sprite sheet to compare against

## Pixel conversion

Each sprite pixel takes the most common palette colour of its block of large-art pixels. Then a
fresh 1 px outline is drawn around the figure, plus inner lines where the large art draws lines.

## Exports

- Sprite sheet PNG with an `animations.json` list (frames, offsets, origin, durations), `_r` and
  mirrored `_l`
- Aseprite "JSON hash" sheet data (TexturePacker, Phaser, Godot importers)
- A GIF per animation
- PNG frames, sprite size and large art

## Screenshots without a person at the screen

The editor can save its window and quit, to check the look from scripts:

| Variable | Meaning |
|---|---|
| `KINETIK_SNAPSHOT=<file.png>` | save the window after a few frames and quit |
| `KINETIK_SNAPSHOT_SIZE=<w>x<h>` | window size in pixels |
| `KINETIK_SNAPSHOT_STATE=<steps>` | comma-separated: `animation=<name>`, `frame=<n>`, `bone=<name>`, `reference=<name>`, `palette=<query>`, `export`, `newcycle`, `graph`, `preview=<a>><b>;<c>@<seconds>` (mix preview: tracks split by `;`, animations played in turn by `>`), `hover=<x>:<y>`, `click=<x>:<y>`, `rclick=<x>:<y>` |
| `KINETIK_UI_SCALE=<factor>` | display scale instead of the monitor's |
